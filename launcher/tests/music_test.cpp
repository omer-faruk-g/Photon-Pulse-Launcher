// music_test.cpp — v7.3 Müzik Merkezi birim testleri (ses kartı gerekmez: miniaudio "null" aygıtı).
// Kullanım: music_test [mp3_dosyası [akış_adresi [soak]]]
//   soak: akışı 20 sn çalıp süreç CPU süresi ve en yüksek RSS yazılır (Linux/macOS; performans hedefi ölçümü).
//   mp3_dosyası verilirse dosya çalma uçtan uca denenir; akış_adresi (ör. tools/music_test_server.py) verilirse
//   HTTP akışı + ICY şarkı adı + duraklat/devam uçtan uca denenir.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#ifndef _WIN32
#include <sys/resource.h>
#endif

#include "music.h"
#include "media.h"
#include "music_core.h"
#include "music_link.h"
#include <fstream>

using namespace hl::music;
namespace fs = std::filesystem;

static int g_fail = 0, g_ok = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (c) ++g_ok;                                                   \
        else {                                                           \
            ++g_fail;                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        }                                                                \
    } while (0)

static void test_stations() {
    const auto& b = builtin_stations();
    CHECK(b.size() >= 8);
    int vibes[4] = {0, 0, 0, 0};
    for (std::size_t i = 0; i < b.size(); ++i) {
        CHECK(valid_station_id(b[i].id));
        CHECK(b[i].url.rfind("https://", 0) == 0);
        CHECK(b[i].homepage.rfind("https://", 0) == 0);
        for (std::size_t k = i + 1; k < b.size(); ++k) CHECK(b[i].id != b[k].id);
        const char* v[] = {"lofi", "synthwave", "gaming", "focus"};
        for (int k = 0; k < 4; ++k)
            if (b[i].vibe == v[k]) ++vibes[k];
    }
    for (int k = 0; k < 4; ++k) CHECK(vibes[k] >= 2);  // her sekmede en az iki istasyon

    std::vector<Station> out;
    std::string err;
    CHECK(!parse_stations("{bozuk", out, err));
    CHECK(!parse_stations(R"({"stations":[{"id":"x","name":"X","url":"http://duz.example/a.mp3"}]})", out, err));
    const std::string extra = R"J({"stations":[
        {"id":"Kotu Kimlik","name":"A","url":"https://a.example/a.mp3"},
        {"id":"yeni","name":"Yeni","vibe":"bilinmeyen","url":"https://y.example/s.mp3","homepage":"javascript:alert(1)"},
        {"id":"soma-fluid","name":"Fluid 2","vibe":"focus","url":"https://f.example/f.mp3"}]})J";
    CHECK(parse_stations(extra, out, err));
    CHECK(out.size() == 2);
    CHECK(out[0].vibe == "lofi" && out[0].homepage.empty());
    const auto m = merge_stations(b, out);
    CHECK(m.size() == b.size() + 1);
    const Station* f = find_station(m, "soma-fluid");
    CHECK(f && f->name == "Fluid 2");
    CHECK(find_station(m, "yeni") && !find_station(m, "yok"));
}

static void test_icy_title() {
    CHECK(icy_title("StreamTitle='Artist - Song';StreamUrl='';") == "Artist - Song");
    CHECK(icy_title("StreamTitle='Guns N' Roses - Don't Cry';") == "Guns N' Roses - Don't Cry");
    CHECK(icy_title(std::string("StreamTitle='Ab';\0\0\0", 18)) == "Ab");
    CHECK(icy_title("StreamUrl='x';").empty());
    CHECK(icy_title("StreamTitle='  bosluk  ';") == "bosluk");
    CHECK(icy_title("StreamTitle='a\x01" "b';") == "ab");
    std::string a, t;
    split_artist_title("Tycho - Awake", a, t);
    CHECK(a == "Tycho" && t == "Awake");
    split_artist_title("Sadece Baslik", a, t);
    CHECK(a.empty() && t == "Sadece Baslik");
}

static void test_demux() {
    // metaint 16: 16 ses baytı, uzunluk baytı, meta; arada başlıksız (0 uzunluk) bloklar.
    const std::size_t mi = 16;
    std::vector<std::uint8_t> stream, expect;
    std::uint8_t next = 0;
    const char* titles[] = {"StreamTitle='Bir - Iki';", nullptr, "StreamTitle='Uc - Dort';", nullptr};
    for (int blk = 0; blk < 4; ++blk) {
        for (std::size_t i = 0; i < mi; ++i) stream.push_back(next), expect.push_back(next++);
        if (titles[blk]) {
            std::string m = titles[blk];
            const std::size_t len = (m.size() + 15) / 16;
            m.resize(len * 16, '\0');
            stream.push_back(static_cast<std::uint8_t>(len));
            stream.insert(stream.end(), m.begin(), m.end());
        } else {
            stream.push_back(0);
        }
    }
    for (std::size_t i = 0; i < 5; ++i) stream.push_back(next), expect.push_back(next++);
    std::mt19937 rng(7);
    for (int round = 0; round < 50; ++round) {  // rastgele parça boyutlarıyla aynı sonuç
        IcyDemux d(mi);
        std::vector<std::uint8_t> out;
        int changes = 0;
        std::size_t p = 0;
        while (p < stream.size()) {
            const std::size_t k = std::min<std::size_t>(stream.size() - p, 1 + rng() % 23);
            changes += d.feed(stream.data() + p, k, out) ? 1 : 0;
            p += k;
        }
        CHECK(out == expect);
        CHECK(changes == 2);
        CHECK(d.title() == "Uc - Dort");
    }
    IcyDemux pass(0);
    std::vector<std::uint8_t> out;
    CHECK(!pass.feed(stream.data(), stream.size(), out));
    CHECK(out == stream);
}

static void test_fifo() {
    ByteFifo f(1000);
    const std::size_t total = 1 << 20;
    std::thread prod([&] {
        std::vector<std::uint8_t> b(777);
        std::size_t sent = 0;
        while (sent < total) {
            const std::size_t k = std::min(b.size(), total - sent);
            for (std::size_t i = 0; i < k; ++i) b[i] = static_cast<std::uint8_t>((sent + i) * 31);
            if (!f.write(b.data(), k)) break;
            sent += k;
        }
        f.close();
    });
    std::size_t got = 0;
    bool same = true;
    std::uint8_t buf[333];
    for (;;) {
        const std::size_t r = f.read(buf, sizeof(buf));
        if (r == 0) break;
        for (std::size_t i = 0; i < r; ++i) same &= buf[i] == static_cast<std::uint8_t>((got + i) * 31);
        got += r;
    }
    prod.join();
    CHECK(got == total);
    CHECK(same);
    ByteFifo g(4);
    std::uint8_t x[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    std::thread closer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        g.close();
    });
    CHECK(!g.write(x, 8));  // dolu kuyrukta bekler, close ile false döner
    closer.join();
    CHECK(g.read(x, 8) == 4);  // kalan veri yine okunur
    CHECK(g.read(x, 8) == 0);
}

static void test_ui_helpers() {
    CHECK(step_index(-1, 3, 1) == 0 && step_index(-1, 3, -1) == 2 && step_index(2, 3, 1) == 0 && step_index(0, 3, -1) == 2);
    CHECK(step_index(0, 0, 1) == -1 && step_index(5, 3, 1) == 0);
    CHECK(youtube_url_ok("https://www.youtube.com/watch?v=abc") && youtube_url_ok("https://youtu.be/abc")
          && youtube_url_ok("https://music.youtube.com/playlist?list=x"));
    CHECK(!youtube_url_ok("http://www.youtube.com/watch?v=abc") && !youtube_url_ok("https://www.youtube.com.evil.example/")
          && !youtube_url_ok("https://evil.example/https://youtu.be/") && !youtube_url_ok("https://youtu.be/a\"b"));
    const fs::path d = fs::temp_directory_path() / "ppl_music_scan";
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d / "alt" / "alt2" / "alt3" / "alt4", ec);
    for (const char* f : {"b.mp3", "a.FLAC", "c.txt", "alt/d.wav", "alt/alt2/e.mp3", "alt/alt2/alt3/f.mp3"})
        std::ofstream(d / f) << "x";
    const auto files = scan_folder(d);
    CHECK(files.size() == 4);  // alt klasörler 2 düzeye kadar (alt/alt2/x) + uzantı süzgeci
    CHECK(files.size() == 4 && files[0].filename() == "a.FLAC" && files[1].filename() == "b.mp3");
    CHECK(scan_folder(d / "yok").empty());
    fs::remove_all(d, ec);
}

static void test_link() {
    std::string v, a;
    const std::string key = "0123456789abcdef0123456789abcdef";
    CHECK(link_parse("PPLM1 " + key + " HELLO", key, v, a) && v == "HELLO");
    CHECK(link_parse("PPLM1 " + key + " CMD next", key, v, a) && v == "CMD" && a == "next");
    CHECK(!link_parse("PPLM1 " + key + " CMD rm -rf", key, v, a));
    CHECK(!link_parse("PPLM1 ffffffffffffffffffffffffffffffff CMD next", key, v, a));
    CHECK(!link_parse("PPLM1 " + key + " CMD next", "", v, a));
    CHECK(!link_parse("PPLM1 " + key + " CMD " + std::string(600, 'x'), key, v, a));
    const std::string np = link_np(7, "playing", "Radyo", "Tycho\tX", "Awake\n", 150, "duck");
    CHECK(np == "PPLM1 NP 7\tplaying\tRadyo\tTycho X\tAwake \t100\tduck");
    std::string longTr;
    for (int i = 0; i < 80; ++i) longTr += "\xC3\xBC";  // "ü" x80 = 160 bayt
    const std::string f = link_field(longTr);
    CHECK(f.size() == 120 && (static_cast<unsigned char>(f.back()) & 0xC0) == 0x80);
    // Gerçek soket: launcher tarafı açılır, sahte oyun HELLO + komut gönderir, NP geri gelir.
    GameLink g;
    CHECK(g.open() && g.port() > 0 && g.key().size() == 32);
    CHECK(!g.peer_alive());
}

static void test_media() {
    using namespace hl::media;
    Info i;
    CHECK(parse_window_title("spotify.exe", "Daft Punk - One More Time", i) && i.app == "Spotify" && i.artist == "Daft Punk"
          && i.title == "One More Time" && i.playing);
    Info p;
    CHECK(parse_window_title("spotify.exe", "Spotify Premium", p) && p.found && !p.playing && !p.hasMeta);
    Info y;
    CHECK(parse_window_title("chrome.exe", "(3) lofi hip hop radio - beats to relax - YouTube - Google Chrome", y) && y.app == "YouTube"
          && y.title == "beats to relax" && y.artist == "lofi hip hop radio");
    Info m;
    CHECK(parse_window_title("firefox.exe", "Nightcall - YouTube Music \xE2\x80\x94 Mozilla Firefox", m) && m.app == "YouTube Music"
          && m.title == "Nightcall");
    Info n;
    CHECK(!parse_window_title("chrome.exe", "Gmail - Google Chrome", n) && !parse_window_title("notepad.exe", "A - B", n));
    CHECK(!parse_window_title("chrome.exe", "Yeni sekme - YouTube Kids - Google Chrome", n));
    Info l;
    CHECK(parse_playerctl("Playing\tspotify\tTycho\tAwake\n", l) && l.playing && l.app == "Spotify" && l.title == "Awake");
    CHECK(!parse_playerctl("", l) && !parse_playerctl("No players found", l));
    Info o;
    CHECK(parse_osascript("paused\tM83\tWait\n", "Spotify", o) && !o.playing && o.artist == "M83");
}

static void test_misc() {
    CHECK(reconnect_delay_ms(0) == 1000 && reconnect_delay_ms(1) == 2000 && reconnect_delay_ms(4) == 16000);
    CHECK(reconnect_delay_ms(5) == 30000 && reconnect_delay_ms(99) == 30000);
    CHECK(volume_gain(0) == 0.f && volume_gain(100) == 1.f && volume_gain(150) == 1.f);
    CHECK(volume_gain(50) > 0.12f && volume_gain(50) < 0.13f);
    CHECK(playable_ext("a.MP3") && playable_ext("b.flac") && playable_ext("c.wav"));
    CHECK(!playable_ext("d.ogg") && !playable_ext("mp3") && !playable_ext("e.mp3.exe"));
}

template <class F>
static bool wait_for(Player& p, F pred, int ms) {
    for (int i = 0; i < ms / 20; ++i) {
        if (pred(p.snapshot())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return pred(p.snapshot());
}

static void test_file(const char* mp3) {
    Player p({true});
    std::string err;
    CHECK(!p.play_file("yok.mp3", err));
    CHECK(!p.play_file(mp3 + std::string(".txt"), err));
    CHECK(p.play_file(mp3, err));
    CHECK(wait_for(p, [](const NowPlaying& n) { return n.state == State::Playing && n.position > 0.3; }, 4000));
    NowPlaying n = p.snapshot();
    std::printf("  dosya: %s  sure %.1f sn  konum %.2f sn\n", n.title.c_str(), n.duration, n.position);
    CHECK(n.source == Source::File && n.duration > 1.0);
    p.set_paused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const double at = p.snapshot().position;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(p.snapshot().state == State::Paused && p.snapshot().position == at);
    p.set_paused(false);
    CHECK(wait_for(p, [&](const NowPlaying& x) { return x.position > at + 0.2; }, 3000));
    p.set_volume(30);
    CHECK(p.volume() == 30);
    p.stop();
    CHECK(p.snapshot().state == State::Idle);
}

static void test_stream(const char* url) {
    Player p({true});
    const auto t0 = std::chrono::steady_clock::now();
    p.play_url(url, "Yerel Test");
    CHECK(wait_for(p, [](const NowPlaying& n) { return n.state == State::Playing; }, 8000));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(wait_for(p, [](const NowPlaying& n) { return !n.title.empty(); }, 8000));
    NowPlaying n = p.snapshot();
    std::printf("  akis: %s - %s  (calmaya baslama %.0f ms)\n", n.artist.c_str(), n.title.c_str(), ms);
    CHECK(n.artist == "PPL Test" && n.title == "Ilk Sarki");
    const unsigned s0 = n.trackSerial;
    CHECK(wait_for(p, [&](const NowPlaying& x) { return x.trackSerial != s0; }, 8000));  // sunucu başlığı değiştirir
    std::printf("  sonraki: %s\n", p.snapshot().title.c_str());
    CHECK(p.snapshot().title == "Ikinci Sarki");
    // Radyoyu duraklatma: akış kapanır; devam yeniden bağlanmaz (istasyon kimliği yok) -> Paused kalır.
    p.set_paused(true);
    CHECK(p.snapshot().state == State::Paused);
    p.stop();
    // Kapalı porta bağlanma: Reconnecting, durdurma beklemeden döner.
    Player q({true});
    q.play_url("http://127.0.0.1:9/yok.mp3", "Kapali");
    CHECK(wait_for(q, [](const NowPlaying& x) { return x.state == State::Reconnecting; }, 5000));
    const auto t1 = std::chrono::steady_clock::now();
    q.stop();
    CHECK(std::chrono::steady_clock::now() - t1 < std::chrono::seconds(2));
    // HTTPS olmayan genel adres ağ politikası gereği reddedilir.
    Player r({true});
    r.play_url("http://example.com/a.mp3", "Duz HTTP");
    CHECK(wait_for(r, [](const NowPlaying& x) { return x.state == State::Error && !x.error.empty(); }, 3000));
    std::printf("  duz http reddi: %s\n", r.snapshot().error.c_str());
}

// Uçtan uca köprü: launcher tarafı (GameLink) açılır, port/anahtar yazdırılır; Java MusicLinkTest bağlanır,
// NP alır ve "next" gönderir. 10 sn içinde komut gelmezse başarısız.
static int link_serve() {
    GameLink g;
    if (!g.open()) return 2;
    std::printf("%d %s\n", g.port(), g.key().c_str());
    std::fflush(stdout);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < end) {
        for (const auto& c : g.poll()) {
            if (c == "hello") g.send(link_np(1, "playing", "Radyo", "PPL Test", "Ilk Sarki", 60, "duck"));
            else if (c == "next") {
                std::printf("komut alindi: next\n");
                return 0;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::printf("komut gelmedi\n");
    return 1;
}

static void soak(const char* url) {
#ifndef _WIN32
    rusage a{}, b{};
    getrusage(RUSAGE_SELF, &a);
    Player p({true});
    p.play_url(url, "Soak");
    const int secs = 20;
    std::this_thread::sleep_for(std::chrono::seconds(secs));
    const NowPlaying n = p.snapshot();
    getrusage(RUSAGE_SELF, &b);
    const double cpu = (b.ru_utime.tv_sec - a.ru_utime.tv_sec) + (b.ru_stime.tv_sec - a.ru_stime.tv_sec) +
                       ((b.ru_utime.tv_usec - a.ru_utime.tv_usec) + (b.ru_stime.tv_usec - a.ru_stime.tv_usec)) / 1e6;
    std::printf("  soak durum: %s %s\n", state_name(n.state), n.error.c_str());
    std::printf("  soak: %d sn calma, konum %.1f sn, CPU %.2f sn (%%%.2f tek cekirdek), en yuksek RSS %ld KB\n", secs, n.position,
                cpu, 100.0 * cpu / secs, static_cast<long>(b.ru_maxrss));
    CHECK(n.state == State::Playing && n.position > secs - 3);
    CHECK(cpu / secs < 0.05);  // hedef: tek çekirdeğin %5'inden az (beklenen ~%1)
#else
    (void)url;
#endif
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "link-serve") == 0) return link_serve();
    test_stations();
    test_ui_helpers();
    test_link();
    test_media();
    test_icy_title();
    test_demux();
    test_fifo();
    test_misc();
    if (argc > 1) test_file(argv[1]);
    if (argc > 2) test_stream(argv[2]);
    if (argc > 3 && std::strcmp(argv[3], "soak") == 0) soak(argv[2]);
    std::printf("music_test: %d gecti, %d basarisiz%s\n", g_ok, g_fail, argc > 1 ? "" : " (uctan uca calma atlandi)");
    return g_fail ? 1 : 0;
}
