// spotify.cpp — v7.6 Spotify Connect (spotify.h).
#include "spotify.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "json.h"
#include "net.h"
#include "sha256.h"
#include "sockutil.h"
#include "vault.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hl::spotify {
namespace {

// Kullanıcıya giden metinler T("...") ile işaretlenir: tools/gen_i18n.cmake bunları çeviri tablosuna toplar, arayüz
// Ts(hata) ile çevirir. Bu dosya testlerde i18n olmadan derlendiği için burada T kimlik fonksiyonudur.
const char* T(const char* s) { return s; }

std::string g_accounts = "https://accounts.spotify.com";
std::string g_api = "https://api.spotify.com/v1";

std::int64_t unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::int64_t steady_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string join_artists(const Json& arr) {
    std::string s;
    for (const Json& a : arr.a) {
        const std::string n = a["name"].str();
        if (n.empty()) continue;
        if (!s.empty()) s += ", ";
        s += n;
    }
    return s;
}

Device device_from(const Json& d) {
    Device o;
    o.id = d["id"].str();
    o.name = d["name"].str();
    o.type = d["type"].str();
    o.active = d["is_active"].type == Json::Bool && d["is_active"].b;
    o.restricted = d["is_restricted"].type == Json::Bool && d["is_restricted"].b;
    o.canVolume = !(d["supports_volume"].type == Json::Bool && !d["supports_volume"].b);
    o.volume = d["volume_percent"].type == Json::Num ? static_cast<int>(d["volume_percent"].n) : -1;
    return o;
}

// ---- PKCE (RFC 7636) ve geri dönüş isteği. accounts.cpp'deki Microsoft girişiyle aynı kurallar; bu dosya testlerde
// hesap koduna bağlanmadan derlensin diye burada da var.
std::string b64url(const std::uint8_t* d, std::size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string o;
    for (std::size_t i = 0; i < n; i += 3) {
        const std::uint32_t v = static_cast<std::uint32_t>(d[i]) << 16 | (i + 1 < n ? static_cast<std::uint32_t>(d[i + 1]) << 8 : 0) |
                                (i + 2 < n ? d[i + 2] : 0);
        o += t[v >> 18 & 63];
        o += t[v >> 12 & 63];
        if (i + 1 < n) o += t[v >> 6 & 63];
        if (i + 2 < n) o += t[v & 63];
    }
    return o;
}
std::string random_token(std::size_t bytes) {
    std::uint8_t b[64] = {0};
    if (bytes > sizeof(b) || !random_bytes(b, bytes)) return "";
    return b64url(b, bytes);
}
std::string url_decode(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') o += ' ';
        else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                 std::isxdigit(static_cast<unsigned char>(s[i + 2])))
            o += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)), i += 2;
        else o += s[i];
    }
    return o;
}

// ---- yerel geri dönüş sunucusu (ms_loopback.cpp ile aynı yaklaşım; yalnızca 127.0.0.1) ----
#ifdef _WIN32
using raw_sock = SOCKET;
bool bad(raw_sock s) { return s == INVALID_SOCKET; }
#else
using raw_sock = int;
bool bad(raw_sock s) { return s < 0; }
#endif
void close_raw(raw_sock s) {
#ifdef _WIN32
    closesocket(s);
#else
    ::close(s);
#endif
}
bool readable(raw_sock s, int ms) {
    fd_set f;
    FD_ZERO(&f);
    FD_SET(s, &f);
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    return select(static_cast<int>(s) + 1, &f, nullptr, nullptr, &tv) > 0;
}
void reply_page(raw_sock c, bool ok, const std::string& msg) {
    std::string safe;
    for (char ch : msg) safe += (ch == '<' || ch == '>' || ch == '&' || ch == '"') ? ' ' : ch;
    const std::string body =
        std::string("<!doctype html><meta charset=utf-8><title>PPL</title><body style=\"font-family:sans-serif;background:#0d1117;"
                    "color:#e6edf3;display:flex;align-items:center;justify-content:center;height:90vh\"><div style=\"text-align:center\">"
                    "<h2>Photon Pulse Launcher &middot; Spotify</h2><p>") +
        (ok ? "Spotify bağlandı. Bu sekmeyi kapatıp launcher'a dönebilirsin.<br>Spotify connected. You can close this tab."
            : "Spotify bağlanamadı / Spotify connection failed: " + safe) +
        "</p></div></body>";
    const std::string res = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n"
                            "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    send(c, res.data(), static_cast<int>(res.size()), 0);
}
// Önce önerilen port, doluysa boş bir port (Spotify PKCE'de loopback portunu yok sayar).
raw_sock listen_loopback(int& port) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        raw_sock ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (bad(ls)) return ls;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<unsigned short>(attempt == 0 ? kRedirectPort : 0));
        socklen_t alen = sizeof(addr);
        if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && listen(ls, 4) == 0 &&
            getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &alen) == 0) {
            port = ntohs(addr.sin_port);
            return ls;
        }
        close_raw(ls);
    }
#ifdef _WIN32
    return INVALID_SOCKET;
#else
    return -1;
#endif
}

} // namespace

std::string pkce_challenge_of(const std::string& verifier) {
    Sha256 h;
    h.update(verifier.data(), verifier.size());
    std::uint8_t d[32];
    h.digest(d);
    return b64url(d, 32);
}

bool parse_callback(const std::string& line, const std::string& state, std::string& code, std::string& err) {
    // "GET /callback?code=...&state=... HTTP/1.1"
    const std::string want = std::string("GET ") + kRedirectPath + "?";
    if (line.rfind(want, 0) != 0) return err = T("beklenmeyen istek"), false;
    const std::size_t q = want.size(), sp = line.find(' ', q);
    if (sp == std::string::npos) return err = T("yanıtta kod yok"), false;
    std::string c, st, e;
    std::size_t s = q;
    while (s < sp) {
        std::size_t e2 = line.find('&', s);
        if (e2 == std::string::npos || e2 > sp) e2 = sp;
        const std::string part = line.substr(s, e2 - s);
        const std::size_t eq = part.find('=');
        if (eq != std::string::npos) {
            const std::string k = part.substr(0, eq), v = url_decode(part.substr(eq + 1));
            if (k == "code") c = v;
            else if (k == "state") st = v;
            else if (k == "error") e = v;
        }
        s = e2 + 1;
    }
    if (!e.empty()) return err = e == "access_denied" ? T("Spotify'da izin verilmedi") : "Spotify: " + e, false;
    if (state.empty() || st != state) return err = T("güvenlik denetimi tutmadı (state)"), false;  // CSRF
    if (c.empty() || c.size() > 4096) return err = T("yanıtta kod yok"), false;
    code = c;
    return true;
}

void set_endpoints_for_test(const std::string& accountsBase, const std::string& apiBase) {
    g_accounts = accountsBase.empty() ? "https://accounts.spotify.com" : accountsBase;
    g_api = apiBase.empty() ? "https://api.spotify.com/v1" : apiBase;
}

std::string redirect_uri(int port) { return "http://127.0.0.1:" + std::to_string(port) + kRedirectPath; }

bool client_id_ok(const std::string& id) {
    if (id.size() != 32) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); });
}

std::string authorize_url(const std::string& clientId, const std::string& redirect, const std::string& challenge,
                          const std::string& state) {
    return g_accounts + "/authorize?client_id=" + url_encode(clientId) + "&response_type=code&redirect_uri=" + url_encode(redirect) +
           "&scope=" + url_encode(kScopes) + "&code_challenge_method=S256&code_challenge=" + url_encode(challenge) +
           "&state=" + url_encode(state);
}

bool parse_token(const std::string& body, std::int64_t now, Tokens& t, std::string& err) {
    Json j;
    if (!json_parse(body, j) || j.type != Json::Obj) return err = T("Spotify yanıtı okunamadı"), false;
    if (!j["error"].str().empty()) {
        const std::string e = j["error"].str(), d = j["error_description"].str();
        if (e == "invalid_grant") return err = T("Spotify girişi geçersiz ya da süresi dolmuş, yeniden bağlan"), false;
        if (e == "invalid_client") return err = T("Client ID geçersiz (Spotify panelindeki kimliği kontrol et)"), false;
        return err = "Spotify: " + (d.empty() ? e : d), false;
    }
    const std::string at = j["access_token"].str();
    if (at.empty() || at.size() > 4096) return err = T("Spotify yanıtında erişim belirteci yok"), false;
    t.access = at;
    if (!j["refresh_token"].str().empty()) t.refresh = j["refresh_token"].str();
    const double exp = j["expires_in"].num(3600);
    t.expiresAt = now + static_cast<std::int64_t>(std::clamp(exp, 60.0, 86400.0));
    return true;
}

std::string tokens_to_json(const std::string& clientId, const Tokens& t) {
    return "{\"clientId\":\"" + json_escape(clientId) + "\",\"refresh\":\"" + json_escape(t.refresh) + "\",\"access\":\"" +
           json_escape(t.access) + "\",\"expiresAt\":" + std::to_string(t.expiresAt) + "}";
}

bool tokens_from_json(const std::string& text, std::string& clientId, Tokens& t) {
    Json j;
    if (!json_parse(text, j) || j.type != Json::Obj) return false;
    clientId = j["clientId"].str();
    t.refresh = j["refresh"].str();
    t.access = j["access"].str();
    t.expiresAt = static_cast<std::int64_t>(j["expiresAt"].num(0));
    return !t.refresh.empty();
}

bool parse_player(const std::string& body, Player& p, std::string& err) {
    p = Player{};
    if (body.find_first_not_of(" \r\n\t") == std::string::npos) return true;  // 204: etkin oynatma yok
    Json j;
    if (!json_parse(body, j) || j.type != Json::Obj) return err = T("Spotify oynatıcı yanıtı okunamadı"), false;
    p.has = true;
    p.playing = j["is_playing"].type == Json::Bool && j["is_playing"].b;
    p.shuffle = j["shuffle_state"].type == Json::Bool && j["shuffle_state"].b;
    p.repeat = j["repeat_state"].str("off");
    if (p.repeat != "off" && p.repeat != "context" && p.repeat != "track") p.repeat = "off";
    p.itemType = j["currently_playing_type"].str("unknown");
    p.progressMs = static_cast<std::int64_t>(j["progress_ms"].num(0));
    if (j.has("device")) p.device = device_from(j["device"]);
    const Json& it = j["item"];
    if (it.type == Json::Obj) {
        p.title = it["name"].str();
        p.uri = it["uri"].str();
        p.durationMs = static_cast<std::int64_t>(it["duration_ms"].num(0));
        if (it["type"].str() == "episode") {
            p.artist = it["show"]["name"].str();
            p.album = p.artist;
        } else {
            p.artist = join_artists(it["artists"]);
            p.album = it["album"]["name"].str();
        }
    } else if (p.itemType == "ad") {
        p.title = "Reklam";
    }
    if (p.durationMs < 0) p.durationMs = 0;
    p.progressMs = std::clamp<std::int64_t>(p.progressMs, 0, p.durationMs > 0 ? p.durationMs : INT64_MAX);
    return true;
}

bool parse_devices(const std::string& body, std::vector<Device>& out, std::string& err) {
    out.clear();
    Json j;
    if (!json_parse(body, j) || j.type != Json::Obj) return err = T("Spotify cihaz listesi okunamadı"), false;
    for (const Json& d : j["devices"].a) {
        Device dv = device_from(d);
        if (dv.id.empty() || dv.name.empty()) continue;  // kimliği olmayan cihaz aktarılamaz
        out.push_back(std::move(dv));
        if (out.size() >= 32) break;
    }
    return true;
}

std::string api_error(int status, const std::string& body) {
    Json j;
    std::string msg, reason;
    if (json_parse(body, j) && j.type == Json::Obj) {
        const Json& e = j["error"];
        if (e.type == Json::Obj) msg = e["message"].str(), reason = e["reason"].str();
        else if (e.type == Json::Str) msg = j["error_description"].str(e.s);
    }
    std::string lower = msg;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (status == 0) return T("Spotify'a ulaşılamadı (internet bağlantısını kontrol et)");
    if (reason == "PREMIUM_REQUIRED" || lower.find("premium") != std::string::npos)
        return T("Spotify Connect komutları Spotify Premium ister (Spotify kuralı). Ücretsiz hesapta YouTube ve Spotify bölümündeki medya kontrolü çalışır.");
    if (reason == "NO_ACTIVE_DEVICE" || status == 404)
        return T("Etkin Spotify cihazı yok: Spotify'ı bilgisayarda ya da telefonda aç ve bir şarkı başlat, ya da aşağıdan bir cihaz seç.");
    if (status == 403 && (lower.find("not registered") != std::string::npos || lower.find("user may not") != std::string::npos ||
                          lower.find("developer") != std::string::npos))
        return T("Bu Spotify hesabı uygulamanda kayıtlı değil: developer.spotify.com panelinde uygulamanın User Management bölümüne hesabının e-postasını ekle (en çok 5 kişi).");
    if (reason == "UNKNOWN" && status == 403) return T("Spotify bu komutu şu an kabul etmedi (reklam çalarken ya da bu cihazda kısıtlı olabilir)");
    if (status == 401) return T("Spotify oturumu geçersiz, yeniden bağlan");
    if (status == 429) return T("Spotify çok sık istek dedi, birkaç saniye bekleniyor");
    if (status >= 500) return "Spotify sunucusu şu an yanıt vermiyor (" + std::to_string(status) + ")";
    return "Spotify hatası " + std::to_string(status) + (msg.empty() ? "" : ": " + msg);
}

std::uint32_t track_serial(const Player& p) {
    const std::string k = p.uri.empty() ? p.artist + "\t" + p.title : p.uri;
    std::uint32_t h = 2166136261u;  // FNV-1a
    for (unsigned char c : k) h = (h ^ c) * 16777619u;
    return h;
}

bool build_request(const Cmd& c, const Player& cur, Req& out) {
    out = Req{};
    switch (c.kind) {
    case CmdKind::Toggle:
        out.method = "PUT";
        out.path = cur.has && cur.playing ? "/me/player/pause" : "/me/player/play";
        return true;
    case CmdKind::Next: out.method = "POST", out.path = "/me/player/next"; return true;
    case CmdKind::Prev: out.method = "POST", out.path = "/me/player/previous"; return true;
    case CmdKind::Volume:
    case CmdKind::VolumeStep: {
        int v = c.n;
        if (c.kind == CmdKind::VolumeStep) {
            if (cur.device.volume < 0) return false;
            v = cur.device.volume + c.n;
        }
        v = std::clamp(v, 0, 100);
        out.method = "PUT", out.path = "/me/player/volume?volume_percent=" + std::to_string(v);
        return true;
    }
    case CmdKind::Seek:
        out.method = "PUT", out.path = "/me/player/seek?position_ms=" + std::to_string(std::max(0, c.n));
        return true;
    case CmdKind::Shuffle:
        out.method = "PUT", out.path = std::string("/me/player/shuffle?state=") + (cur.shuffle ? "false" : "true");
        return true;
    case CmdKind::Repeat: {
        const std::string next = cur.repeat == "off" ? "context" : cur.repeat == "context" ? "track" : "off";
        out.method = "PUT", out.path = "/me/player/repeat?state=" + next;
        return true;
    }
    case CmdKind::Transfer:
        if (c.s.empty() || c.s.size() > 128 || c.s.find('"') != std::string::npos || c.s.find('\\') != std::string::npos) return false;
        out.method = "PUT", out.path = "/me/player", out.body = "{\"device_ids\":[\"" + c.s + "\"],\"play\":true}";
        return true;
    case CmdKind::Refresh: return false;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Connect

void Connect::configure(const std::filesystem::path& store, const std::string& clientId) {
    std::lock_guard<std::mutex> l(mu_);
    store_ = store;
    std::string plain, err, savedId;
    Tokens t;
    const bool has = vault_read_file(store, plain, err) && !plain.empty() && tokens_from_json(plain, savedId, t);
    if (clientId != clientId_ || tok_.refresh.empty()) {
        tok_ = has && savedId == clientId ? t : Tokens{};
        if (has && savedId != clientId) {
            std::error_code ec;
            std::filesystem::remove(store, ec);  // başka uygulamanın girişi: geçersiz
        }
    }
    clientId_ = clientId;
    st_.state = !client_id_ok(clientId) ? Status::NoClient : tok_.refresh.empty() ? Status::LoggedOut : Status::Ready;
    pollNow_ = true;
    cv_.notify_all();
}

void Connect::start() {
    if (th_.joinable() || demo_) return;
    {
        std::lock_guard<std::mutex> l(mu_);
        quit_ = false;
        pollNow_ = true;
    }
    th_ = std::thread([this] { loop(); });
}

void Connect::stop() {
    {
        std::lock_guard<std::mutex> l(mu_);
        quit_ = true;
    }
    cancel_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    cancel_ = false;
}

void Connect::login() {
    std::lock_guard<std::mutex> l(mu_);
    if (!client_id_ok(clientId_)) return;
    wantLogin_ = true;
    cancel_ = false;
    st_.err.clear();
    st_.state = Status::LoggingIn;
    cv_.notify_all();
}

void Connect::cancel_login() { cancel_ = true; }

void Connect::logout() {
    std::lock_guard<std::mutex> l(mu_);
    wantLogout_ = true;
    cancel_ = true;
    cv_.notify_all();
}

void Connect::command(const Cmd& c) {
    std::lock_guard<std::mutex> l(mu_);
    if (q_.size() < 16) q_.push_back(c);
    cv_.notify_all();
}

Status Connect::status() const {
    std::lock_guard<std::mutex> l(mu_);
    return st_;
}

void Connect::demo(const Status& s) {
    std::lock_guard<std::mutex> l(mu_);
    st_ = s;
    st_.polledAtMs = steady_ms();
    demo_ = true;
}

bool Connect::ready() const {
    std::lock_guard<std::mutex> l(mu_);
    return st_.state == Status::Ready;
}

void Connect::save() {
    std::string err, id;
    Tokens t;
    {
        std::lock_guard<std::mutex> l(mu_);
        id = clientId_, t = tok_;
    }
    if (!store_.empty()) vault_write_file(store_, tokens_to_json(id, t), err);
}

bool Connect::do_login(std::string& err) {
    std::string clientId;
    {
        std::lock_guard<std::mutex> l(mu_);
        clientId = clientId_;
    }
    if (!sock_init()) return err = T("ağ başlatılamadı"), false;
    int port = 0;
    raw_sock ls = listen_loopback(port);
    if (bad(ls)) return err = T("yerel dinleyici açılamadı"), false;
    const std::string redirect = redirect_uri(port), verifier = random_token(48), state = random_token(16);
    if (verifier.empty() || state.empty()) return close_raw(ls), err = T("rastgele sayı üretilemedi"), false;
    const std::string url = authorize_url(clientId, redirect, pkce_challenge_of(verifier), state);
    {
        std::lock_guard<std::mutex> l(mu_);
        st_.authUrl = url;
    }
    if (opener_) opener_(url);  // testlerde yok: tarayıcıyı test kendisi taklit eder
    const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    std::string code;
    while (code.empty()) {
        if (cancel_) return close_raw(ls), err = T("Giriş iptal edildi"), false;
        if (std::chrono::steady_clock::now() > until) return close_raw(ls), err = T("5 dakikada giriş yapılmadı, yeniden dene"), false;
        if (!readable(ls, 250)) continue;
        raw_sock c = accept(ls, nullptr, nullptr);
        if (bad(c)) continue;
        std::string head;
        char buf[2048];
        while (head.find("\r\n") == std::string::npos && head.size() < 16384 && readable(c, 3000)) {
            const int n = static_cast<int>(recv(c, buf, sizeof(buf), 0));
            if (n <= 0) break;
            head.append(buf, static_cast<std::size_t>(n));
        }
        const std::string line = head.substr(0, head.find("\r\n"));
        const std::string want = std::string("GET ") + kRedirectPath;
        if (line.rfind(want, 0) != 0 || (line.size() > want.size() && line[want.size()] != '?' && line[want.size()] != ' ')) {
            close_raw(c);  // favicon ve başka istekler
            continue;
        }
        std::string perr;
        const bool ok = parse_callback(line, state, code, perr);
        reply_page(c, ok, perr);
        close_raw(c);
        if (!ok) {
            code.clear();
            if (perr == T("güvenlik denetimi tutmadı (state)")) continue;  // eski bir sekme: asıl yanıtı beklemeye devam
            close_raw(ls);
            return err = perr, false;
        }
    }
    close_raw(ls);
    const HttpResult r = http_post(g_accounts + "/api/token",
                                   "grant_type=authorization_code&code=" + url_encode(code) + "&redirect_uri=" + url_encode(redirect) +
                                       "&client_id=" + url_encode(clientId) + "&code_verifier=" + url_encode(verifier),
                                   "application/x-www-form-urlencoded");
    Tokens t;
    if (!parse_token(r.body, unix_now(), t, err)) {
        if (r.status == 0) err = "Spotify'a ulaşılamadı: " + r.err;
        return false;
    }
    if (t.refresh.empty()) return err = T("Spotify yenileme belirteci vermedi"), false;
    {
        std::lock_guard<std::mutex> l(mu_);
        tok_ = t;
    }
    save();
    return true;
}

bool Connect::ensure_token(std::string& err) {
    Tokens t;
    std::string clientId;
    {
        std::lock_guard<std::mutex> l(mu_);
        t = tok_, clientId = clientId_;
    }
    if (t.refresh.empty()) return err = T("Spotify'a bağlı değil"), false;
    if (!t.access.empty() && t.expiresAt - unix_now() > 60) return true;
    const HttpResult r = http_post(g_accounts + "/api/token",
                                   "grant_type=refresh_token&refresh_token=" + url_encode(t.refresh) + "&client_id=" + url_encode(clientId),
                                   "application/x-www-form-urlencoded");
    if (r.status == 0) return err = T("Spotify'a ulaşılamadı (internet bağlantısını kontrol et)"), false;
    if (!parse_token(r.body, unix_now(), t, err)) {
        if (r.status == 400 || r.status == 401) {  // geri alınmış / geçersiz: yeniden giriş gerekir
            std::lock_guard<std::mutex> l(mu_);
            tok_ = Tokens{};
            st_.state = Status::LoggedOut;
            std::error_code ec;
            std::filesystem::remove(store_, ec);
        }
        return false;
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        tok_ = t;
    }
    save();
    return true;
}

int Connect::api(const std::string& method, const std::string& path, const std::string& body, std::string& resp) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::string err;
        if (!ensure_token(err)) {
            resp = err;
            return -1;
        }
        std::string access;
        {
            std::lock_guard<std::mutex> l(mu_);
            access = tok_.access;
        }
        const std::vector<std::string> h = {"Authorization: Bearer " + access};
        HttpResult r;
        if (method == "GET") r = http_get(g_api + path, h);
        else r = http_send(method, g_api + path, body, "application/json", h);
        if (r.status == 401 && attempt == 0) {  // belirteç erken düşmüş: bir kez yenile
            std::lock_guard<std::mutex> l(mu_);
            tok_.expiresAt = 0;
            continue;
        }
        resp = r.status == 0 ? r.err : r.body;
        return r.status;
    }
    return 401;
}

void Connect::poll(bool devices) {
    std::string body;
    const int s = api("GET", "/me/player?additional_types=episode", "", body);
    {
        std::lock_guard<std::mutex> l(mu_);
        if (s < 0) {
            st_.err = body, errMs_ = steady_ms();
            return;
        }
        if (s != 200 && s != 204) {
            st_.err = api_error(s, body), errMs_ = steady_ms();
            if (s == 429) backoffUntil_ = steady_ms() + 10000;
            return;
        }
        Player p;
        std::string err;
        if (parse_player(s == 204 ? "" : body, p, err)) {
            st_.p = p, st_.polledAtMs = steady_ms();
            if (steady_ms() - errMs_ > 8000) st_.err.clear();  // eski hata 8 sn sonra kalkar
        }
        else st_.err = err, errMs_ = steady_ms();
    }
    if (!devices) return;
    std::string dbody;
    if (api("GET", "/me/player/devices", "", dbody) != 200) return;
    std::vector<Device> d;
    std::string err;
    if (!parse_devices(dbody, d, err)) return;
    std::lock_guard<std::mutex> l(mu_);
    st_.devices = std::move(d);
}

void Connect::loop() {
    std::int64_t lastPoll = 0, lastDevices = 0;
    for (;;) {
        std::vector<Cmd> cmds;
        bool doLogin = false, doLogout = false, pollNow = false;
        {
            std::unique_lock<std::mutex> l(mu_);
            const int mode = mode_.load();
            const std::int64_t every = mode >= 2 ? 2000 : mode == 1 ? 8000 : INT64_MAX / 4;
            cv_.wait_for(l, std::chrono::milliseconds(250), [&] { return quit_ || wantLogin_ || wantLogout_ || pollNow_ || !q_.empty(); });
            if (quit_) return;
            doLogin = wantLogin_, doLogout = wantLogout_;
            wantLogin_ = wantLogout_ = false;
            cmds.swap(q_);
            pollNow = pollNow_ || steady_ms() - lastPoll >= every;
            pollNow_ = false;
            if (doLogout) {
                tok_ = Tokens{};
                st_ = Status{};
                st_.state = client_id_ok(clientId_) ? Status::LoggedOut : Status::NoClient;
                std::error_code ec;
                std::filesystem::remove(store_, ec);
                cancel_ = false;
                continue;
            }
            if (st_.state != Status::Ready && !doLogin) {
                if (!cmds.empty() && st_.state != Status::LoggingIn) st_.err = T("Önce Spotify'a bağlan"), errMs_ = steady_ms();
                continue;
            }
            if (steady_ms() < backoffUntil_) pollNow = false;
        }
        if (doLogin) {
            std::string err;
            const bool ok = do_login(err);
            std::lock_guard<std::mutex> l(mu_);
            st_.authUrl.clear();
            st_.state = ok ? Status::Ready : (tok_.refresh.empty() ? Status::LoggedOut : Status::Ready);
            st_.err = ok ? "" : err, errMs_ = steady_ms();
            cancel_ = false;
            if (ok) pollNow_ = true;
            lastDevices = 0;
            continue;
        }
        bool needDevices = false;
        for (const Cmd& c : cmds) {
            Player cur;
            {
                std::lock_guard<std::mutex> l(mu_);
                cur = st_.p;
            }
            if (c.kind == CmdKind::Refresh) {
                needDevices = true;
                continue;
            }
            Req rq;
            if (!build_request(c, cur, rq)) continue;
            std::string body;
            int s = api(rq.method, rq.path, rq.body, body);
            // Etkin cihaz yok ve oynat denendi: tek cihaz (ya da bilgisayar) varsa ona aktarıp çal.
            if (s == 404 && c.kind == CmdKind::Toggle) {
                std::vector<Device> devs;
                {
                    std::lock_guard<std::mutex> l(mu_);
                    devs = st_.devices;
                }
                if (devs.empty()) {
                    std::string db;
                    if (api("GET", "/me/player/devices", "", db) == 200) {
                        std::string e;
                        parse_devices(db, devs, e);
                    }
                }
                const Device* pick = nullptr;
                for (const Device& d : devs)
                    if (!d.restricted && (d.type == "Computer" || !pick)) pick = &d;
                if (pick) {
                    Cmd t{CmdKind::Transfer, 0, pick->id};
                    if (build_request(t, cur, rq)) s = api(rq.method, rq.path, rq.body, body);
                }
            }
            std::lock_guard<std::mutex> l(mu_);
            if (s < 0) st_.err = body, errMs_ = steady_ms();
            else if (s >= 200 && s < 300) {
                st_.err.clear();
                // Anında geri bildirim: bir sonraki yoklamaya kadar arayüz eski durumu göstermesin.
                if (c.kind == CmdKind::Toggle && st_.p.has) st_.p.playing = !st_.p.playing;
                if ((c.kind == CmdKind::Volume || c.kind == CmdKind::VolumeStep) && st_.p.device.volume >= 0) {
                    const std::string v = rq.path.substr(rq.path.find('=') + 1);
                    st_.p.device.volume = std::atoi(v.c_str());
                }
                if (c.kind == CmdKind::Seek) st_.p.progressMs = c.n, st_.polledAtMs = steady_ms();
                if (c.kind == CmdKind::Transfer) needDevices = true;
            } else {
                st_.err = api_error(s, body), errMs_ = steady_ms();
                if (s == 429) backoffUntil_ = steady_ms() + 10000;
            }
            pollNow = true;
        }
        if (!cmds.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(350));  // Spotify durumu otursun
        if (pollNow || needDevices) {
            const std::int64_t now = steady_ms();
            const bool devs = needDevices || now - lastDevices > 20000;
            poll(devs);
            lastPoll = steady_ms();
            if (devs) lastDevices = lastPoll;
        }
    }
}

} // namespace hl::spotify
