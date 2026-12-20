// relay.cpp — bkz. relay.h
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include "relay.h"

#include <cctype>
#include <chrono>
#include <cstring>

#include "json.h"
#include "net.h"
#include "sockutil.h"
#include "wsclient.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hl {

namespace {

constexpr const char* kAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

// ---- küçük TCP yardımcıları (yalnızca 127.0.0.1) ----
#ifdef _WIN32
using fd_t = SOCKET;
using socklen_t = int;
#else
using fd_t = int;
#endif

fd_t to_fd(std::intptr_t s) { return static_cast<fd_t>(s); }

void tune(std::intptr_t s) {
    int one = 1;
    setsockopt(to_fd(s), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
}

bool readable(std::intptr_t s, int ms) {
#ifdef _WIN32
    WSAPOLLFD p{to_fd(s), POLLRDNORM, 0};
    return WSAPoll(&p, 1, ms) > 0;
#else
    pollfd p{to_fd(s), POLLIN, 0};
    return ::poll(&p, 1, ms) > 0;
#endif
}

long tcp_read(std::intptr_t s, char* b, std::size_t n) {
    return static_cast<long>(::recv(to_fd(s), b, static_cast<int>(n), 0));
}

bool tcp_write_all(std::intptr_t s, const char* p, std::size_t n) {
    while (n) {
#ifdef _WIN32
        const int w = ::send(to_fd(s), p, static_cast<int>(n), 0);
#else
        const long w = ::send(to_fd(s), p, n, MSG_NOSIGNAL);
#endif
        if (w <= 0) return false;
        p += w;
        n -= static_cast<std::size_t>(w);
    }
    return true;
}

void tcp_shutdown(std::intptr_t s) {
#ifdef _WIN32
    ::shutdown(to_fd(s), SD_BOTH);
#else
    ::shutdown(to_fd(s), SHUT_RDWR);
#endif
}

std::intptr_t tcp_connect_local(int port) {
    sock_init();
    const fd_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return -1;
#else
    if (s < 0) return -1;
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        sock_close(static_cast<std::intptr_t>(s));
        return -1;
    }
    tune(static_cast<std::intptr_t>(s));
    return static_cast<std::intptr_t>(s);
}

std::intptr_t tcp_listen_local(int& port) {
    sock_init();
    const fd_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return -1;
#else
    if (s < 0) return -1;
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = 0;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // yalnızca bu bilgisayar: ağdaki başkası bu kapıyı kullanamaz
    socklen_t len = sizeof(a);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0 || ::listen(s, 16) != 0 ||
        ::getsockname(s, reinterpret_cast<sockaddr*>(&a), &len) != 0) {
        sock_close(static_cast<std::intptr_t>(s));
        return -1;
    }
    port = ntohs(a.sin_port);
    return static_cast<std::intptr_t>(s);
}

std::intptr_t tcp_accept(std::intptr_t l) {
    const fd_t s = ::accept(to_fd(l), nullptr, nullptr);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return -1;
#else
    if (s < 0) return -1;
#endif
    tune(static_cast<std::intptr_t>(s));
    return static_cast<std::intptr_t>(s);
}

} // namespace

// Bir TCP bağlantısı + onu taşıyan WebSocket. Kendi iş parçacığında yaşar; close() her iki ucu da uyandırır.
struct RelayConn {
    std::intptr_t     tcp = -1;
    WsClient          ws;
    std::thread       th;
    std::atomic<bool> done{false}, closed{false};
    void close() {
        if (closed.exchange(true)) return;
        if (tcp >= 0) tcp_shutdown(tcp);
        ws.close();
    }
    ~RelayConn() {
        close();
        if (th.joinable()) th.join();
        if (tcp >= 0) sock_close(tcp);
    }
};

namespace {

// İki yönlü boru. TCP -> WS yönünde okumalar birleştirilir (relay.h). Bir uç kapanınca ikisi de kapanır.
void pump(RelayConn& c) {
    std::thread down([&c] {
        std::string m;
        for (;;) {
            const WsClient::Rx r = c.ws.recv(m);
            if (r == WsClient::Rx::Closed) break;
            if (r == WsClient::Rx::Binary && !tcp_write_all(c.tcp, m.data(), m.size())) break;
        }
        c.close();
    });
    std::string acc;
    acc.reserve(kRelayCoalesceBytes + 65536);
    char buf[65536];
    for (;;) {
        const long n = tcp_read(c.tcp, buf, sizeof(buf));
        if (n <= 0) break;
        acc.assign(buf, static_cast<std::size_t>(n));
        int waited = 0;
        while (acc.size() < kRelayCoalesceBytes && waited < kRelayCoalesceMaxMs && readable(c.tcp, kRelayCoalesceStepMs)) {
            const long m = tcp_read(c.tcp, buf, sizeof(buf));
            if (m <= 0) break;
            acc.append(buf, static_cast<std::size_t>(m));
            waited += kRelayCoalesceStepMs;
        }
        if (!c.ws.send_binary(acc.data(), acc.size())) break;
    }
    c.close();
    down.join();
}

void prune(std::list<std::shared_ptr<RelayConn>>& l) {
    for (auto it = l.begin(); it != l.end();)
        if ((*it)->done) it = l.erase(it);  // ~RelayConn iş parçacığını toplar
        else ++it;
}

} // namespace

// ============================================================ kod ve adresler
bool relay_code_parse(const std::string& input, std::string& code) {
    std::string s;
    for (char ch : input) {
        if (ch == '-' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        s.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
    }
    if (s.rfind("PPL:", 0) == 0) s = s.substr(4);
    else if (s.size() == kRelayCodeLen + 3 && s.rfind("PPL", 0) == 0) s = s.substr(3);
    if (s.size() != static_cast<std::size_t>(kRelayCodeLen)) return false;
    for (char ch : s)
        if (!std::strchr(kAlphabet, ch) || ch == 0) return false;
    code = s;
    return true;
}

std::string relay_code_format(const std::string& code) {
    std::string o = "PPL";
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (i % 4 == 0) o.push_back('-');
        o.push_back(code[i]);
    }
    return o;
}

std::string relay_address(const std::string& code) { return "ppl:" + code; }

std::string relay_ws_base(const std::string& u) {
    std::string b;
    if (u.rfind("https://", 0) == 0) b = "wss://" + u.substr(8);
    else if (u.rfind("http://", 0) == 0) b = "ws://" + u.substr(7);
    else return "";
    while (!b.empty() && b.back() == '/') b.pop_back();
    return b;
}

int relay_room_exists(const std::string& relayUrl, const std::string& code, std::string& err) {
    std::string u = relayUrl;
    while (!u.empty() && u.back() == '/') u.pop_back();
    const HttpResult r = http_get(u + "/v1/room/" + code);
    if (r.status == 200) return 1;
    if (r.status == 404 || r.status == 400) return 0;
    err = r.status == 0 ? "Röleye ulaşılamadı: " + r.err : "Röle hata verdi (HTTP " + std::to_string(r.status) + ")";
    return -1;
}

// ============================================================ dünya sahibi
void RelayHost::set_state(State s, const std::string& err, const std::string& code) {
    std::lock_guard<std::mutex> l(m_);
    st_.state = s;
    st_.err = err;
    if (!code.empty()) st_.code = code;
    if (s != State::Live) st_.guests = 0;
}

RelayHost::Status RelayHost::status() const {
    std::lock_guard<std::mutex> l(m_);
    Status s = st_;
    s.guests = 0;
    for (const auto& c : conns_)
        if (!c->done) ++s.guests;
    return s;
}

void RelayHost::start(const std::string& relayUrl, int lanPort) {
    stop();
    stop_ = false;
    {
        std::lock_guard<std::mutex> l(m_);
        st_ = Status{};
        st_.state = State::Connecting;
    }
    th_ = std::thread([this, relayUrl, lanPort] { run(relay_ws_base(relayUrl), lanPort); });
}

void RelayHost::stop() {
    stop_ = true;
    cv_.notify_all();
    std::shared_ptr<WsClient> ctl;
    {
        std::lock_guard<std::mutex> l(m_);
        ctl = ctl_;
    }
    if (ctl) ctl->close();
    if (th_.joinable()) th_.join();
    if (ping_.joinable()) ping_.join();
    std::list<std::shared_ptr<RelayConn>> conns;
    {
        std::lock_guard<std::mutex> l(m_);
        conns.swap(conns_);
        ctl_.reset();
        st_ = Status{};
    }
    for (auto& c : conns) c->close();
    conns.clear();  // iş parçacıkları burada toplanır
}

void RelayHost::run(std::string base, int lanPort) {
    if (base.empty()) return set_state(State::Failed, "Röle adresi geçersiz");
    auto ctl = std::make_shared<WsClient>();
    {
        std::lock_guard<std::mutex> l(m_);
        ctl_ = ctl;
    }
    std::string err;
    int http = 0;
    if (!ctl->connect(base + "/v1/host", err, &http))
        return set_state(State::Failed, http == 429 || http == 503 ? "Röle şu an dolu ya da günlük ücretsiz kotası bitti. Biraz sonra tekrar dene." : err);
    std::string msg;
    if (ctl->recv(msg) != WsClient::Rx::Text) return set_state(State::Failed, "Röle yanıt vermedi");
    Json hello;
    if (!json_parse(msg, hello) || hello["t"].str() != "hello") return set_state(State::Failed, "Röle beklenmeyen yanıt verdi");
    const std::string code = hello["code"].str(), key = hello["key"].str();
    std::string chk;
    if (!relay_code_parse(code, chk) || key.empty()) return set_state(State::Failed, "Röle geçersiz kod verdi");
    set_state(State::Live, {}, code);

    // Denetim bağlantısını canlı tut (Cloudflare "ping"i nesneyi uyandırmadan yanıtlar).
    ping_ = std::thread([this, ctl] {
        std::mutex dm;
        std::unique_lock<std::mutex> l(dm);
        while (!stop_) {
            cv_.wait_for(l, std::chrono::seconds(25), [this] { return stop_.load(); });
            if (stop_ || !ctl->send_text("ping")) break;
        }
    });

    while (!stop_) {
        const WsClient::Rx r = ctl->recv(msg);
        if (r == WsClient::Rx::Closed) break;
        if (r != WsClient::Rx::Text) continue;
        Json j;
        if (!json_parse(msg, j) || j["t"].str() != "open") continue;
        const long long id = static_cast<long long>(j["id"].num(-1));
        if (id <= 0) continue;
        auto c = std::make_shared<RelayConn>();
        {
            std::lock_guard<std::mutex> l(m_);
            prune(conns_);
            conns_.push_back(c);
            ++st_.totalConns;
        }
        const std::string url = base + "/v1/accept/" + code + "/" + std::to_string(id) + "?k=" + key;
        RelayConn* cp = c.get();
        c->th = std::thread([cp, url, lanPort] {
            std::string e;
            cp->tcp = tcp_connect_local(lanPort);
            if (cp->tcp >= 0 && cp->ws.connect(url, e)) pump(*cp);
            cp->close();
            cp->done = true;
        });
    }
    cv_.notify_all();
    if (!stop_) set_state(State::Failed, "Röle bağlantısı koptu. Paylaşımı yeniden başlat (davet kodu değişir).");
}

// ============================================================ konuk
std::string RelayGuest::code() const {
    std::lock_guard<std::mutex> l(m_);
    return code_;
}
std::string RelayGuest::last_error() const {
    std::lock_guard<std::mutex> l(m_);
    return err_;
}

bool RelayGuest::start(const std::string& relayUrl, const std::string& code, int& localPort, std::string& err) {
    stop();
    const std::string base = relay_ws_base(relayUrl);
    if (base.empty()) return err = "Röle adresi geçersiz", false;
    const int ex = relay_room_exists(relayUrl, code, err);
    if (ex < 0) return false;
    if (ex == 0) return err = "Bu davet kodunda açık bir dünya yok. Kod yanlış olabilir ya da arkadaşın paylaşımı durdurdu.", false;
    int port = 0;
    const std::intptr_t l = tcp_listen_local(port);
    if (l < 0) return err = "Yerel port açılamadı", false;
    {
        std::lock_guard<std::mutex> g(m_);
        base_ = base;
        code_ = code;
        err_.clear();
    }
    lsock_ = l;
    port_ = port;
    localPort = port;
    stop_ = false;
    listening_ = true;
    th_ = std::thread([this] { accept_loop(); });
    return true;
}

void RelayGuest::stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    if (lsock_ >= 0) sock_close(lsock_), lsock_ = -1;
    std::list<std::shared_ptr<RelayConn>> conns;
    {
        std::lock_guard<std::mutex> l(m_);
        conns.swap(conns_);
    }
    for (auto& c : conns) c->close();
    conns.clear();
    listening_ = false;
    port_ = 0;
    open_ = 0;
}

void RelayGuest::accept_loop() {
    while (!stop_) {
        if (!readable(lsock_, 200)) continue;
        const std::intptr_t s = tcp_accept(lsock_);
        if (s < 0) continue;
        auto c = std::make_shared<RelayConn>();
        c->tcp = s;
        std::string url;
        {
            std::lock_guard<std::mutex> l(m_);
            prune(conns_);
            conns_.push_back(c);
            url = base_ + "/v1/join/" + code_;
        }
        RelayConn* cp = c.get();
        ++open_;
        c->th = std::thread([this, cp, url] {
            std::string e;
            int http = 0;
            if (!cp->ws.connect(url, e, &http)) {
                std::lock_guard<std::mutex> l(m_);
                err_ = http == 404 ? "Arkadaşın paylaşımı durdurdu ya da kod geçersiz."
                       : http == 429 ? "Dünya dolu (aynı anda en çok 8 arkadaş)."
                                     : e;
            } else {
                // Dünya sahibinin launcher'ı veri bağlantısını açınca röle "ready" der. 15 sn içinde gelmezse vazgeç.
                std::atomic<bool> ready{false};
                std::thread dog([cp, &ready] {
                    for (int i = 0; i < 150 && !ready && !cp->closed; ++i)
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    if (!ready) cp->close();
                });
                std::string m;
                if (cp->ws.recv(m) == WsClient::Rx::Text && m.find("\"ready\"") != std::string::npos) {
                    ready = true;
                    dog.join();
                    pump(*cp);
                } else {
                    ready = true;
                    dog.join();
                    std::lock_guard<std::mutex> l(m_);
                    err_ = "Arkadaşının launcher'ı yanıt vermedi.";
                }
            }
            cp->close();
            cp->done = true;
            --open_;
        });
    }
}

} // namespace hl
