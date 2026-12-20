// relay_test.cpp — v7.8 PPL Röle.
//   relay_test                 birim testleri (ağ yok): WebSocket çerçeveleme, el sıkışma anahtarı, davet kodu
//   relay_test <röle-url>      + uçtan uca: gerçek RelayHost/RelayGuest yerel röleyle (wrangler dev) ve sahte LAN dünyasıyla
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "relay.h"
#include "sockutil.h"
#include "wsclient.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace hl;

static int g_fail = 0, g_ok = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (c) ++g_ok;                                                   \
        else { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

static void unit() {
    // RFC 6455 4.2.2 örneği
    CHECK(ws::accept_key("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    const std::uint8_t b[] = {'M', 'a', 'n'};
    CHECK(ws::base64(b, 3) == "TWFu" && ws::base64(b, 2) == "TWE=" && ws::base64(b, 1) == "TQ==");

    // Maskeli istemci çerçevesi: RFC 5.7 "Hello" örneği
    const std::uint8_t mask[4] = {0x37, 0xfa, 0x21, 0x3d};
    const std::string f = ws::encode(ws::kText, "Hello", 5, mask);
    const unsigned char want[] = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
    CHECK(f.size() == sizeof(want) && std::memcmp(f.data(), want, sizeof(want)) == 0);
    CHECK(ws::encode(ws::kBinary, std::string(200, 'x').data(), 200, mask).size() == 2 + 2 + 4 + 200);
    CHECK(ws::encode(ws::kBinary, std::string(70000, 'x').data(), 70000, mask).size() == 2 + 8 + 4 + 70000);

    // Sunucu çerçeveleri: parçalı ileti + araya giren ping, bayt bayt beslenir
    std::string s;
    s += std::string("\x01\x03Hel", 5);           // text, FIN=0
    s += std::string("\x89\x02hi", 4);            // ping
    s += std::string("\x80\x02lo", 4);            // devam, FIN=1
    std::string big(300, 'z');
    s += std::string("\x82\x7e\x01\x2c", 4) + big;  // binary 300 bayt (16 bit uzunluk)
    ws::Parser p;
    std::vector<std::pair<int, std::string>> got;
    for (char ch : s) {
        p.feed(&ch, 1);
        ws::Op op;
        std::string pl, err;
        while (p.next(op, pl, err) == ws::Parser::kMessage) got.emplace_back(op, pl);
    }
    CHECK(got.size() == 3);
    CHECK(got.size() == 3 && got[0].first == ws::kPing && got[0].second == "hi");
    CHECK(got.size() == 3 && got[1].first == ws::kText && got[1].second == "Hello");
    CHECK(got.size() == 3 && got[2].first == ws::kBinary && got[2].second == big);
    {
        ws::Parser q;
        q.feed("\x82\x81\x00\x00\x00\x00x", 7);  // maskeli sunucu çerçevesi: reddedilir
        ws::Op op;
        std::string pl, err;
        CHECK(q.next(op, pl, err) == ws::Parser::kError);
    }

    // Davet kodu
    std::string c;
    CHECK(relay_code_parse("PPL-ABCD-EFGH-JKLM-NPQR", c) && c == "ABCDEFGHJKLMNPQR");
    CHECK(relay_code_parse("ppl:abcdefghjklmnpqr", c) && c == "ABCDEFGHJKLMNPQR");
    CHECK(relay_code_parse(" abcd efgh jklm npqr ", c));
    CHECK(!relay_code_parse("PPL-ABCD-EFGH-JKLM-NPQ0", c));  // 0 alfabede yok
    CHECK(!relay_code_parse("ABCD", c));
    CHECK(!relay_code_parse("85.100.20.30:25565", c));
    CHECK(relay_code_format("ABCDEFGHJKLMNPQR") == "PPL-ABCD-EFGH-JKLM-NPQR");
    CHECK(relay_address("ABCDEFGHJKLMNPQR") == "ppl:ABCDEFGHJKLMNPQR");
    CHECK(relay_ws_base("https://ppl-relay.x.workers.dev/") == "wss://ppl-relay.x.workers.dev");
    CHECK(relay_ws_base("http://127.0.0.1:8787") == "ws://127.0.0.1:8787");
    CHECK(relay_ws_base("ftp://x").empty());
    WsClient w;
    std::string err;
    CHECK(!w.connect("ws://example.com/x", err));  // şifresiz ws yalnızca yerel ağda
}

// ---- uçtan uca ----
#ifdef _WIN32
using fd_t = SOCKET;
#else
using fd_t = int;
#endif

// Sahte LAN dünyası: her bağlantıda gelen her baytı +1 yaparak geri yollar.
struct FakeWorld {
    fd_t l{};
    int port = 0;
    std::atomic<bool> stop{false};
    std::atomic<int> accepted{0};
    std::thread th;
    std::vector<std::thread> conns;
    void start() {
        sock_init();
        l = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(l, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        ::listen(l, 16);
        socklen_t len = sizeof(a);
        ::getsockname(l, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        th = std::thread([this] {
            while (!stop) {
                pollfd pf{l, POLLIN, 0};
                if (::poll(&pf, 1, 100) <= 0) continue;
                fd_t s = ::accept(l, nullptr, nullptr);
                if (s < 0) continue;
                ++accepted;
                conns.emplace_back([s] {
                    char b[65536];
                    for (;;) {
                        const long n = ::recv(s, b, sizeof(b), 0);
                        if (n <= 0) break;
                        for (long i = 0; i < n; ++i) b[i] = static_cast<char>(b[i] + 1);
                        if (::send(s, b, n, MSG_NOSIGNAL) != n) break;
                    }
                    sock_close(static_cast<sock_t>(s));
                });
            }
        });
    }
    ~FakeWorld() {
        stop = true;
        if (th.joinable()) th.join();
        for (auto& t : conns) t.join();
        sock_close(static_cast<sock_t>(l));
    }
};

static fd_t dial(int port) {
    fd_t s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) return -1;
    return s;
}

static bool read_exact(fd_t s, std::string& out, std::size_t n, int timeoutMs) {
    char b[65536];
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (out.size() < n) {
        pollfd pf{s, POLLIN, 0};
        const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count());
        if (ms <= 0 || ::poll(&pf, 1, ms) <= 0) return false;
        const long r = ::recv(s, b, sizeof(b), 0);
        if (r <= 0) return false;
        out.append(b, static_cast<std::size_t>(r));
    }
    return true;
}

static void e2e(const std::string& url) {
    FakeWorld world;
    world.start();
    RelayHost host;
    host.start(url, world.port);
    RelayHost::Status st;
    for (int i = 0; i < 100; ++i) {
        st = host.status();
        if (st.state == RelayHost::State::Live || st.state == RelayHost::State::Failed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(st.state == RelayHost::State::Live);
    if (st.state != RelayHost::State::Live) {
        std::printf("host: %s\n", st.err.c_str());
        return;
    }
    std::printf("davet kodu %s\n", relay_code_format(st.code).c_str());

    RelayGuest guest;
    int lp = 0;
    std::string err;
    CHECK(!guest.start(url, "ABCDEFGHJKLMNPQR", lp, err));  // böyle bir oda yok
    CHECK(guest.start(url, st.code, lp, err));
    if (!lp) {
        std::printf("guest: %s\n", err.c_str());
        return;
    }

    // Aynı anda 3 bağlantı (oyun + sunucu listesi yoklamaları gibi), her biri 1 MB gidip dönüşür.
    std::vector<std::thread> ts;
    std::atomic<int> good{0};
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < 3; ++k)
        ts.emplace_back([&, k] {
            fd_t s = dial(lp);
            if (s < 0) return;
            std::string sent;
            for (int i = 0; i < (1 << 20); ++i) sent.push_back(static_cast<char>((i * 7 + k) & 0xFF));
            std::thread wr([&] {
                for (std::size_t off = 0; off < sent.size(); off += 1500) {  // küçük parçalar: birleştirme sınanır
                    const std::size_t n = std::min<std::size_t>(1500, sent.size() - off);
                    if (::send(s, sent.data() + off, n, MSG_NOSIGNAL) != static_cast<long>(n)) break;
                }
            });
            std::string back;
            const bool ok = read_exact(s, back, sent.size(), 30000);
            wr.join();
            bool same = ok;
            for (std::size_t i = 0; same && i < sent.size(); ++i) same = back[i] == static_cast<char>(sent[i] + 1);
            if (same) ++good;
            sock_close(static_cast<sock_t>(s));
        });
    for (auto& t : ts) t.join();
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(good == 3);
    std::printf("3 x 1 MB gidiş-dönüş: %.2f sn\n", sec);

    // Küçük ileti gecikmesi (tek paket, birleştirme penceresi ~2 ms)
    {
        fd_t s = dial(lp);
        double worst = 0;
        bool ok = s >= 0;
        for (int i = 0; ok && i < 20; ++i) {
            const auto a = std::chrono::steady_clock::now();
            ::send(s, "ping", 4, MSG_NOSIGNAL);
            std::string r;
            ok = read_exact(s, r, 4, 5000) && r == "qjoh";
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
            if (i > 0) worst = std::max(worst, ms);  // ilk ileti bağlantı kurulumunu (röle el sıkışması) da içerir
            if (getenv("RELAY_TEST_VERBOSE")) std::printf("  %d: %.1f ms\n", i, ms);
        }
        CHECK(ok);
        CHECK(worst < 50);  // yerel rölede birkaç ms olmalı; birleştirme penceresi tek paketi bekletmemeli
        std::printf("küçük paket en kötü gidiş-dönüş (yerel röle): %.1f ms\n", worst);
        // Dünya sahibi paylaşımı durdurunca konuğun bağlantısı kapanır
        host.stop();
        std::string r;
        CHECK(!read_exact(s, r, 1, 5000));
        sock_close(static_cast<sock_t>(s));
    }
    CHECK(world.accepted >= 4);
    std::string e2;
    CHECK(relay_room_exists(url, st.code, e2) == 0);
    guest.stop();
}

// Elle deneme: relay_test host <röle-url> <lan-port>   |   relay_test guest <röle-url> <kod>
// (ör. bir Minecraft sunucusunu ya da LAN dünyasını röle üzerinden açmak için). Ctrl+C ile çıkılır.
static int cli(int argc, char** argv) {
    const std::string mode = argv[1], url = argv[2];
    if (mode == "host" && argc > 3) {
        RelayHost h;
        h.start(url, std::atoi(argv[3]));
        std::string shown;
        for (;;) {
            const auto st = h.status();
            if (st.state == RelayHost::State::Failed) return std::printf("hata: %s\n", st.err.c_str()), 1;
            if (st.state == RelayHost::State::Live && shown != st.code) {
                shown = st.code;
                std::printf("davet kodu: %s\n", relay_code_format(st.code).c_str());
                std::fflush(stdout);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
    if (mode == "guest" && argc > 3) {
        std::string code, err;
        if (!relay_code_parse(argv[3], code)) return std::printf("kod geçersiz\n"), 1;
        RelayGuest g;
        int port = 0;
        if (!g.start(url, code, port, err)) return std::printf("hata: %s\n", err.c_str()), 1;
        std::printf("yerel kapı: 127.0.0.1:%d\n", port);
        std::fflush(stdout);
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return std::printf("kullanım: relay_test [host <url> <port> | guest <url> <kod> | <url>]\n"), 2;
}

int main(int argc, char** argv) {
    if (argc > 3) return cli(argc, argv);
    unit();
    if (argc > 1) e2e(argv[1]);
    std::printf("%s: %d ok, %d fail\n", g_fail ? "FAIL" : "OK", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
