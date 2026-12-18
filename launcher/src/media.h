// media.h — v7.3 Evrensel Medya Kontrolü: bilgisayarda başka bir uygulamada çalan müziği (Spotify, YouTube /
// YouTube Music sekmesi, diğer çalarlar) launcher'dan ve oyundan yönetir. Ses launcher'dan geçmez, hesap gerekmez.
//   Windows: komutlar sistem medya tuşlarıyla (SendInput VK_MEDIA_*; Windows bunları etkin medya oturumuna, yani
//            SMTC'ye verir). Şarkı adı Spotify penceresinin ya da YouTube sekmesinin başlığından okunur.
//   Linux:   MPRIS (playerctl varsa bilgi + komut; yoksa dbus-send ile yalnızca komut).
//   macOS:   Spotify / Music uygulaması AppleScript (osascript) ile.
// poll() dış süreç çalıştırabilir: yalnızca arka plan thread'inden (MediaWatcher) çağrılır.
#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hl::media {

struct Info {
    bool        found = false;    // yönetilebilir bir çalar bulundu
    bool        hasMeta = false;  // şarkı adı okunabildi
    bool        playing = false;  // biliniyorsa (Windows'ta YouTube için bilinmez: true sayılır)
    std::string app;              // "Spotify", "YouTube", "YouTube Music", playerctl oyuncu adı
    std::string artist, title;
};

enum class Cmd { PlayPause, Next, Prev, VolUp, VolDown };

// Saf ayrıştırıcılar (testli).
// Windows pencere başlığı: exe "spotify.exe" + "Sanatçı - Şarkı" | tarayıcı + "Şarkı - YouTube - Google Chrome" ...
bool parse_window_title(const std::string& exeLower, const std::string& title, Info& out);
// playerctl metadata --format '{{status}}\t{{playerName}}\t{{artist}}\t{{title}}' çıktısı
bool parse_playerctl(const std::string& line, Info& out);
// osascript çıktısı: "playing\tSanatçı\tŞarkı" (uygulama adı ayrı verilir)
bool parse_osascript(const std::string& line, const std::string& app, Info& out);

Info poll();
bool send(Cmd c, std::string& err);

// Arka planda 2 sn arayla poll() çalıştırır; komutları sıraya alır. Kapalıyken thread yok.
class Watcher {
public:
    ~Watcher() { stop(); }
    void start();
    void stop();
    bool running() const { return th_.joinable(); }
    Info info() const;
    void command(Cmd c);  // hemen döner
    std::string last_error() const;

private:
    void loop();
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::thread th_;
    bool quit_ = false;
    std::vector<Cmd> q_;
    Info info_;
    std::string err_;
};

} // namespace hl::media
