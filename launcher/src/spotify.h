// spotify.h — v7.6 Spotify Connect: Spotify'ı (bilgisayardaki, telefondaki ya da hoparlördeki Spotify) launcher'dan ve
// oyunun içinden Spotify Web API ile yönetir. Ses launcher'dan geçmez: çalan yer Spotify uygulamasının kendisidir.
//
// Neden "kendi Client ID": Şubat 2026'dan beri Spotify'ın kişisel (Personal, eski adıyla geliştirme) uygulamaları
// yalnızca Premium hesaplarla ve uygulama başına 5 kullanıcıyla çalışır. Ortak bir PPL kimliği 5 kişide dolardı.
// Bu yüzden her kullanıcı developer.spotify.com'da 1 dakikada kendi uygulamasını açar, Client ID'yi launcher'a yapıştırır.
// Gizli anahtar (client secret) yoktur: giriş PKCE ile yapılır (RFC 7636), launcher şifreyi hiç görmez.
//
// Giriş: varsayılan tarayıcı açılır, Spotify http://127.0.0.1:<port>/callback adresine döner (yalnızca bu bilgisayar).
// Spotify PKCE isteklerinde loopback adresinin portunu yok sayar (yol aynı olmalı); yine de önerilen port 43819'dur,
// kullanıcı panele tam olarak http://127.0.0.1:43819/callback yazar. 'localhost' Spotify'da yasaktır.
// Belirteçler (refresh token) vault ile şifreli saklanır: <data_dir>/spotify.bin.
//
// Hepsi arka plan thread'inde (Connect) çalışır; arayüz yalnızca status() kopyasını okur, command() hemen döner.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace hl::spotify {

constexpr int         kRedirectPort = 43819;
constexpr const char* kRedirectPath = "/callback";
constexpr const char* kScopes = "user-read-playback-state user-modify-playback-state user-read-currently-playing";
constexpr const char* kDashboard = "https://developer.spotify.com/dashboard";

std::string redirect_uri(int port);          // http://127.0.0.1:<port>/callback
bool        client_id_ok(const std::string& id);  // 32 onaltılık karakter
std::string authorize_url(const std::string& clientId, const std::string& redirect, const std::string& challenge,
                          const std::string& state);

std::string pkce_challenge_of(const std::string& verifier);  // base64url(SHA-256), dolgusuz
// Tarayıcının yerel sunucuya getirdiği istek satırı ("GET /callback?code=..&state=.. HTTP/1.1"); state tutmazsa reddeder.
bool parse_callback(const std::string& requestLine, const std::string& state, std::string& code, std::string& err);

// Testler yerel sahte sunucuya yönlendirir (yalnızca test ikilisi çağırır). Boş: gerçek Spotify adresleri.
void set_endpoints_for_test(const std::string& accountsBase, const std::string& apiBase);

struct Tokens {
    std::string   access, refresh;
    std::int64_t  expiresAt = 0;  // unix saniye
};
// /api/token yanıtı. Yanıtta refresh_token yoksa eskisi korunur (Spotify yenilemede bazen yenisini vermez).
bool        parse_token(const std::string& body, std::int64_t now, Tokens& t, std::string& err);
std::string tokens_to_json(const std::string& clientId, const Tokens& t);
bool        tokens_from_json(const std::string& text, std::string& clientId, Tokens& t);

struct Device {
    std::string id, name, type;  // type: Computer, Smartphone, Speaker, TV...
    bool        active = false, restricted = false, canVolume = true;
    int         volume = -1;
};
struct Player {
    bool         has = false;  // etkin bir oynatma var (204 = yok)
    bool         playing = false, shuffle = false;
    std::string  repeat = "off";  // off | context | track
    std::string  itemType;        // track | episode | ad | unknown
    std::string  title, artist, album, uri;
    std::int64_t progressMs = 0, durationMs = 0;
    Device       device;
};
bool parse_player(const std::string& body, Player& p, std::string& err);  // boş gövde (204) -> has=false, true
bool parse_devices(const std::string& body, std::vector<Device>& out, std::string& err);
// API hatasını kullanıcıya gösterilecek Türkçe metne çevirir (Premium yok, cihaz yok, 5 kullanıcı sınırı...).
std::string api_error(int status, const std::string& body);
// Sanatçı - şarkı tekrar adı (cihaz değişip aynı şarkı sürerken HUD tekrar açılmasın diye URI'den).
std::uint32_t track_serial(const Player& p);

enum class CmdKind { Toggle, Next, Prev, Volume, VolumeStep, Seek, Shuffle, Repeat, Transfer, Refresh };
struct Cmd {
    Cmd() = default;
    Cmd(CmdKind k, int num = 0, std::string str = {}) : kind(k), n(num), s(std::move(str)) {}
    CmdKind     kind = CmdKind::Refresh;
    int         n = 0;  // Volume: 0-100, VolumeStep: ± yüzde, Seek: ms
    std::string s;      // Transfer: cihaz kimliği
};
struct Req {
    std::string method, path, body;  // path: /me/player/... (sorgu dahil)
};
// Komutu Web API isteğine çevirir (saf, testli). cur: son bilinen durum (Toggle/Shuffle/Repeat/VolumeStep için).
bool build_request(const Cmd& c, const Player& cur, Req& out);

struct Status {
    enum State { NoClient, LoggedOut, LoggingIn, Ready } state = NoClient;
    std::string         err;      // son hata (boş: yok)
    std::string         authUrl;  // giriş sırasında: tarayıcı açılmazsa elle yapıştırmak için
    Player              p;
    std::vector<Device> devices;
    std::int64_t        polledAtMs = 0;  // steady ms; ilerlemeyi arayüz kendisi ilerletir
};

class Connect {
public:
    ~Connect() { stop(); }
    // store: şifreli belirteç dosyası. Client ID değişirse eski giriş silinir.
    void   configure(const std::filesystem::path& store, const std::string& clientId);
    void   start();
    void   stop();
    bool   running() const { return th_.joinable() || demo_; }
    // Giriş adresini varsayılan tarayıcıda açar (launcher: open_url). Verilmezse adres yalnızca status().authUrl'de.
    void   set_opener(std::function<bool(const std::string&)> f) { opener_ = std::move(f); }
    void   login();         // tarayıcıyla giriş (arka planda; en çok 5 dk)
    void   cancel_login();
    void   logout();        // belirteçleri siler
    void   command(const Cmd& c);
    // 0: yoklama yok (Spotify kaynağı seçili değil), 1: 8 sn'de bir, 2: 2 sn'de bir (launcher görünür ya da oyun açık)
    void   set_mode(int m) { mode_ = m; }
    Status status() const;
    // Yalnızca --shot ekran görüntüsü: ağsız örnek durum (thread başlatılmaz, belirteç yok).
    void   demo(const Status& s);
    bool   ready() const;

private:
    void loop();
    bool do_login(std::string& err);
    bool ensure_token(std::string& err);
    int  api(const std::string& method, const std::string& path, const std::string& body, std::string& resp);
    void poll(bool devices);
    void save();

    mutable std::mutex      mu_;
    std::condition_variable cv_;
    std::thread             th_;
    bool                    quit_ = false, wantLogin_ = false, wantLogout_ = false, pollNow_ = false;
    std::atomic<bool>       cancel_{false};
    std::atomic<int>        mode_{1};
    bool                    demo_ = false;
    std::vector<Cmd>        q_;
    std::filesystem::path   store_;
    std::function<bool(const std::string&)> opener_;
    std::string             clientId_;
    Tokens                  tok_;
    Status                  st_;
    std::int64_t            backoffUntil_ = 0, errMs_ = 0;
};

} // namespace hl::spotify
