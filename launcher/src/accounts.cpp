// accounts.cpp — bkz. accounts.h
#include "accounts.h"

#include <cctype>
#include <map>

#include <chrono>
#include <ctime>
#include <thread>

#include "job.h"
#include "json.h"
#include "net.h"
#include "sha256.h"
#include "vault.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace hl {

namespace {

constexpr const char* kTypeKeys[kAccTypeCount] = {"offline", "password", "mail", "microsoft", "photonchat"};
constexpr const char* kTypeLabels[kAccTypeCount] = {"Şifresiz", "Şifreli", "Mail", "Microsoft", "PhotonChat"};

std::int64_t now_s() { return static_cast<std::int64_t>(std::time(nullptr)); }

void kv(std::string& s, const char* k, const std::string& v) {
    s += std::string(",\"") + k + "\":\"" + json_escape(v) + "\"";
}

// Boş olmayan, uzunluğu sınırlı metin (sunucudan gelen alanlar için).
std::string clip(const std::string& s, std::size_t n) { return s.size() > n ? s.substr(0, n) : s; }

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

bool parse_body(const HttpResult& r, Json& j, std::string& err, const char* what) {
    if (r.status == 0) {
        err = std::string(what) + ": " + (r.err.empty() ? "bağlantı kurulamadı" : r.err);
        return false;
    }
    std::string perr;
    if (!json_parse(r.body, j, &perr)) {
        err = std::string(what) + ": " + (r.ok() ? "geçersiz yanıt" : r.err);
        return false;
    }
    return true;
}

// ---- Microsoft zinciri ----
const char* kMsBase = "https://login.microsoftonline.com/consumers/oauth2/v2.0/";
const char* kMsScope = "XboxLive.signin offline_access";

bool xbox_chain(const std::string& msAccess, Account& a, std::string& err) {
    const std::vector<std::string> jh = {"Accept: application/json"};
    // 1) Xbox Live kullanıcı belirteci
    std::string body = "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\",\"RpsTicket\":\"d=" +
                       json_escape(msAccess) + "\"},\"RelyingParty\":\"http://auth.xboxlive.com\",\"TokenType\":\"JWT\"}";
    Json x;
    HttpResult r = http_post("https://user.auth.xboxlive.com/user/authenticate", body, "application/json", jh);
    if (!parse_body(r, x, err, "Xbox Live") || !r.ok()) {
        if (err.empty()) err = "Xbox Live: " + r.err;
        return false;
    }
    const std::string xbl = x["Token"].str();
    const std::string uhs = x["DisplayClaims"]["xui"][std::size_t(0)]["uhs"].str();
    if (xbl.empty() || uhs.empty()) {
        err = "Xbox Live: belirteç alınamadı";
        return false;
    }
    // 2) XSTS (Minecraft hizmetleri için)
    body = "{\"Properties\":{\"SandboxId\":\"RETAIL\",\"UserTokens\":[\"" + json_escape(xbl) +
           "\"]},\"RelyingParty\":\"rp://api.minecraftservices.com/\",\"TokenType\":\"JWT\"}";
    Json xs;
    r = http_post("https://xsts.auth.xboxlive.com/xsts/authorize", body, "application/json", jh);
    if (!parse_body(r, xs, err, "XSTS")) return false;
    if (!r.ok()) {
        const double code = xs["XErr"].num(0);
        if (code == 2148916233.0) err = "Bu Microsoft hesabının Xbox profili yok (xbox.com'da bir kez giriş yap)";
        else if (code == 2148916235.0) err = "Xbox Live bu ülkede kullanılamıyor";
        else if (code == 2148916238.0) err = "Çocuk hesabı: bir aile grubuna eklenmesi gerekiyor";
        else err = "XSTS: " + r.err;
        return false;
    }
    const std::string xsts = xs["Token"].str();
    a.xuid = xs["DisplayClaims"]["xui"][std::size_t(0)]["xid"].str(a.xuid);
    // 3) Minecraft girişi
    Json m;
    r = http_post("https://api.minecraftservices.com/authentication/login_with_xbox",
                  "{\"identityToken\":\"XBL3.0 x=" + json_escape(uhs) + ";" + json_escape(xsts) + "\"}", "application/json", jh);
    if (!parse_body(r, m, err, "Minecraft girişi") || !r.ok() || m["access_token"].str().empty()) {
        if (err.empty()) err = "Minecraft girişi: " + r.err;
        return false;
    }
    a.mcToken = m["access_token"].str();
    a.mcExpires = now_s() + static_cast<std::int64_t>(m["expires_in"].num(86400));
    // 4) Profil (oyun satın alınmamışsa 404)
    Json p;
    r = http_get("https://api.minecraftservices.com/minecraft/profile", {"Authorization: Bearer " + a.mcToken});
    if (r.status == 404) {
        err = "Bu Microsoft hesabında Minecraft: Java Edition yok";
        return false;
    }
    if (!parse_body(r, p, err, "Minecraft profili") || !r.ok() || p["id"].str().empty()) {
        if (err.empty()) err = "Minecraft profili: " + r.err;
        return false;
    }
    a.uuid = p["id"].str();
    a.name = p["name"].str();
    return true;
}

bool ms_token(const std::string& form, Json& j, HttpResult& r, std::string& err) {
    r = http_post(std::string(kMsBase) + "token", form, "application/x-www-form-urlencoded", {"Accept: application/json"});
    return parse_body(r, j, err, "Microsoft");
}

// ---- PhotonChat ----
std::string strip_slash(std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

} // namespace

const char* acc_type_key(AccType t) { return kTypeKeys[static_cast<int>(t)]; }
const char* acc_type_label(AccType t) { return kTypeLabels[static_cast<int>(t)]; }
AccType acc_type_from(const std::string& key) {
    for (int i = 0; i < kAccTypeCount; ++i)
        if (key == kTypeKeys[i]) return static_cast<AccType>(i);
    return AccType::Offline;
}

Account* AccountStore::find(const std::string& id) {
    for (auto& a : list)
        if (a.id == id) return &a;
    return nullptr;
}
const Account* AccountStore::active_account() const {
    for (const auto& a : list)
        if (a.id == active) return &a;
    return list.empty() ? nullptr : &list.front();
}

fs::path accounts_path(const std::string& mcDir) { return P(mcDir) / "photonpulse" / "accounts.bin"; }

std::string random_hex(int bytes) {
    std::uint8_t b[32] = {0};
    if (bytes > 32) bytes = 32;
    if (!random_bytes(b, static_cast<std::size_t>(bytes))) {  // olmaması gerekir; yine de tekrarsız bir değer üret
        const auto t = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        for (int i = 0; i < bytes; ++i) b[i] = static_cast<std::uint8_t>(t >> ((i % 8) * 8)) ^ static_cast<std::uint8_t>(i * 131);
    }
    return to_hex(b, static_cast<std::size_t>(bytes));
}

std::string accounts_to_json(const AccountStore& s) {
    std::string o = "{\"v\":1";
    kv(o, "active", s.active);
    kv(o, "deviceFip", s.deviceFip);
    kv(o, "deviceId", s.deviceId);
    if (!s.deviceSecret.empty()) kv(o, "deviceSecret", s.deviceSecret);
    o += ",\"friends\":[";
    for (std::size_t i = 0; i < s.friends.size(); ++i) {
        const Friend& f = s.friends[i];
        o += std::string(i ? "," : "") + "{\"id\":\"" + json_escape(f.id) + "\"";
        kv(o, "name", f.name);
        kv(o, "via", f.via);
        if (!f.pcAddress.empty()) kv(o, "pcAddress", f.pcAddress);
        o += ",\"addedAt\":" + std::to_string(f.addedAt) + "}";
    }
    o += "],\"invites\":[";
    for (std::size_t i = 0; i < s.invites.size(); ++i)
        o += std::string(i ? "," : "") + "{\"code\":\"" + json_escape(s.invites[i].code) +
             "\",\"expires\":" + std::to_string(s.invites[i].expires) + "}";
    o += "]";
    if (!s.mineskinKey.empty()) o += ",\"mineskinKey\":\"" + json_escape(s.mineskinKey) + "\"";
    o += ",\"accounts\":[";
    for (std::size_t i = 0; i < s.list.size(); ++i) {
        const Account& a = s.list[i];
        if (i) o += ",";
        o += "{\"id\":\"" + json_escape(a.id) + "\"";
        kv(o, "type", acc_type_key(a.type));
        kv(o, "name", a.name);
        kv(o, "uuid", a.uuid);
        if (!a.email.empty()) kv(o, "email", a.email);
        if (a.locked()) kv(o, "salt", a.salt), kv(o, "hash", a.hash);
        if (a.type == AccType::Microsoft) {
            kv(o, "msRefresh", a.msRefresh);
            kv(o, "mcToken", a.mcToken);
            kv(o, "xuid", a.xuid);
            o += ",\"mcExpires\":" + std::to_string(a.mcExpires);
        }
        if (a.type == AccType::PhotonChat) {
            kv(o, "pcOwner", a.pcOwner);
            kv(o, "pcOwnerName", a.pcOwnerName);
            kv(o, "pcServer", a.pcServer);
            kv(o, "pcCode", a.pcCode);
        }
        o += "}";
    }
    o += "]}";
    return o;
}

bool accounts_from_json(const std::string& text, AccountStore& s, std::string& err) {
    s = AccountStore{};
    Json j;
    if (!json_parse(text, j, &err)) return false;
    s.active = j["active"].str();
    s.deviceFip = j["deviceFip"].str();
    s.deviceId = j["deviceId"].str();
    s.deviceSecret = j["deviceSecret"].str();
    s.mineskinKey = j["mineskinKey"].str();
    for (const Json& e : j["friends"].a) {
        Friend f;
        f.id = e["id"].str();
        f.name = e["name"].str();
        f.via = e["via"].str();
        f.pcAddress = e["pcAddress"].str();
        f.addedAt = static_cast<std::int64_t>(e["addedAt"].num(0));
        if (!f.id.empty()) s.friends.push_back(f);
    }
    for (const Json& e : j["invites"].a) {
        OwnInvite v{e["code"].str(), static_cast<std::int64_t>(e["expires"].num(0))};
        if (!v.code.empty()) s.invites.push_back(v);
    }
    for (const Json& e : j["accounts"].a) {
        Account a;
        a.id = e["id"].str();
        a.type = acc_type_from(e["type"].str());
        a.name = e["name"].str();
        a.uuid = e["uuid"].str();
        a.email = e["email"].str();
        a.salt = e["salt"].str();
        a.hash = e["hash"].str();
        a.msRefresh = e["msRefresh"].str();
        a.mcToken = e["mcToken"].str();
        a.xuid = e["xuid"].str();
        a.mcExpires = static_cast<std::int64_t>(e["mcExpires"].num(0));
        a.pcOwner = e["pcOwner"].str();
        a.pcOwnerName = e["pcOwnerName"].str();
        a.pcServer = e["pcServer"].str();
        a.pcCode = e["pcCode"].str();
        if (a.id.empty() || a.name.empty()) continue;
        if (a.uuid.empty()) a.uuid = offline_uuid(a.name);
        s.list.push_back(a);
    }
    return true;
}

bool accounts_load(const fs::path& p, AccountStore& s, std::string& err) {
    std::string plain;
    if (!vault_read_file(p, plain, err)) return false;
    if (plain.empty()) {
        s = AccountStore{};
        return true;
    }
    return accounts_from_json(plain, s, err);
}

bool accounts_save(const fs::path& p, const AccountStore& s, std::string& err) {
    return vault_write_file(p, accounts_to_json(s), err);
}

void set_password(Account& a, const std::string& pass) {
    a.salt = random_hex(16);
    std::uint8_t h[32];
    pbkdf2_sha256(pass, a.salt, kPbkdfIter, h, sizeof(h));
    a.hash = to_hex(h, sizeof(h));
}

bool check_password(const Account& a, const std::string& pass) {
    if (a.salt.empty() || a.hash.size() != 64) return false;
    std::uint8_t h[32];
    pbkdf2_sha256(pass, a.salt, kPbkdfIter, h, sizeof(h));
    const std::string x = to_hex(h, sizeof(h));
    unsigned diff = 0;  // sabit süreli karşılaştırma
    for (std::size_t i = 0; i < 64; ++i) diff |= static_cast<unsigned>(x[i] ^ a.hash[i]);
    return diff == 0;
}

bool valid_email(const std::string& e) {
    const std::size_t at = e.find('@');
    if (at == std::string::npos || at == 0 || e.find('@', at + 1) != std::string::npos || e.size() > 254) return false;
    const std::size_t dot = e.find('.', at + 2);
    if (dot == std::string::npos || dot + 1 >= e.size()) return false;
    for (char c : e)
        if (c == ' ' || static_cast<unsigned char>(c) < 0x21) return false;
    return true;
}

Auth account_auth(const Account& a, const std::string& clientId) {
    if (a.type != AccType::Microsoft) return offline_auth(a.name);
    Auth au;
    au.name = a.name;
    au.uuid = a.uuid;
    au.token = a.mcToken;
    au.userType = "msa";
    au.xuid = a.xuid;
    au.clientId = clientId;
    return au;
}

bool open_url(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return false;  // yalnızca https adresleri
#ifdef _WIN32
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", P(url).wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    const std::string x = opener_command();  // v7.0: macOS /usr/bin/open
    std::string err;
    return !x.empty() && spawn_detached({x, url}, exe_dir(), data_file("xdg-open.log"), err) > 0;
#endif
}

// ---- Microsoft ----
bool ms_device_start(const std::string& clientId, MsDeviceCode& out, std::string& err) {
    if (clientId.empty()) {
        err = "Microsoft uygulama kimliği (msClientId) ayarlı değil";
        return false;
    }
    Json j;
    const HttpResult r = http_post(std::string(kMsBase) + "devicecode",
                                   "client_id=" + url_encode(clientId) + "&scope=" + url_encode(kMsScope),
                                   "application/x-www-form-urlencoded", {"Accept: application/json"});
    if (!parse_body(r, j, err, "Microsoft")) return false;
    if (!r.ok() || j["device_code"].str().empty()) {
        err = "Microsoft: " + j["error_description"].str(r.err);
        return false;
    }
    out.deviceCode = j["device_code"].str();
    out.userCode = j["user_code"].str();
    out.verifyUrl = j["verification_uri"].str("https://www.microsoft.com/link");
    out.message = j["message"].str();
    out.interval = static_cast<int>(j["interval"].num(5));
    out.expiresIn = static_cast<int>(j["expires_in"].num(900));
    if (out.interval < 1) out.interval = 5;
    return true;
}

bool ms_device_finish(const std::string& clientId, const MsDeviceCode& dc, Account& a, Job& job, std::string& err) {
    const std::string form = "grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&client_id=" +
                             url_encode(clientId) + "&device_code=" + url_encode(dc.deviceCode);
    int interval = dc.interval;
    const std::int64_t until = now_s() + dc.expiresIn;
    job.stage("Tarayıcıda kodu gir: " + dc.userCode);
    for (;;) {
        for (int i = 0; i < interval * 10; ++i) {
            if (job.cancel) {
                err = "İptal edildi";
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (now_s() > until) {
            err = "Kodun süresi doldu, yeniden dene";
            return false;
        }
        Json j;
        HttpResult r;
        if (!ms_token(form, j, r, err)) return false;
        if (r.ok()) {
            a.msRefresh = j["refresh_token"].str();
            job.stage("Xbox Live ve Minecraft girişi");
            a.type = AccType::Microsoft;
            return xbox_chain(j["access_token"].str(), a, err);
        }
        const std::string e = j["error"].str();
        if (e == "authorization_pending") continue;
        if (e == "slow_down") {
            interval += 5;
            continue;
        }
        err = e == "authorization_declined" ? "Giriş reddedildi"
            : e == "expired_token"          ? "Kodun süresi doldu, yeniden dene"
                                            : "Microsoft: " + j["error_description"].str(r.err);
        return false;
    }
}

// ---- v7.4 Microsoft tek tık girişi (tarayıcı + yerel geri dönüş adresi, PKCE) ----
std::string ms_client_id(const std::string& cfgId) {
    if (!cfgId.empty()) return cfgId;
#ifdef PPL_MS_CLIENT_ID
    return PPL_MS_CLIENT_ID;
#else
    return "";
#endif
}

std::string base64url(const std::uint8_t* d, std::size_t n) {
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
    return o;  // dolgu yok (RFC 7636)
}

std::string pkce_verifier() {
    std::uint8_t b[48] = {0};
    if (!random_bytes(b, sizeof(b))) return "";
    return base64url(b, sizeof(b));  // 64 karakter, [A-Za-z0-9-_]
}

std::string pkce_challenge(const std::string& verifier) {
    Sha256 h;
    h.update(verifier.data(), verifier.size());
    std::uint8_t d[32];
    h.digest(d);
    return base64url(d, 32);
}

std::string ms_authorize_url(const std::string& clientId, const std::string& redirect, const std::string& challenge,
                             const std::string& state) {
    return std::string(kMsBase) + "authorize?client_id=" + url_encode(clientId) + "&response_type=code&redirect_uri=" +
           url_encode(redirect) + "&response_mode=query&scope=" + url_encode(kMsScope) + "&code_challenge=" + url_encode(challenge) +
           "&code_challenge_method=S256&state=" + url_encode(state) + "&prompt=select_account";
}

namespace {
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
} // namespace

bool ms_parse_redirect(const std::string& head, const std::string& state, std::string& code, std::string& err) {
    // "GET /?code=...&state=... HTTP/1.1"
    if (head.rfind("GET /", 0) != 0) return err = "beklenmeyen istek", false;
    const std::size_t q = head.find('?'), sp = head.find(' ', 4);
    if (q == std::string::npos || sp == std::string::npos || q > sp) return err = "yanıtta kod yok", false;
    std::map<std::string, std::string> kv;
    std::size_t s = q + 1;
    while (s < sp) {
        std::size_t e = head.find('&', s);
        if (e == std::string::npos || e > sp) e = sp;
        const std::string part = head.substr(s, e - s);
        const std::size_t eq = part.find('=');
        if (eq != std::string::npos) kv[part.substr(0, eq)] = url_decode(part.substr(eq + 1));
        s = e + 1;
    }
    if (kv.count("error")) return err = kv["error_description"].empty() ? kv["error"] : kv["error_description"], false;
    if (kv["state"] != state || state.empty()) return err = "güvenlik denetimi tutmadı (state)", false;  // CSRF
    code = kv["code"];
    if (code.empty() || code.size() > 4096) return err = "yanıtta kod yok", false;
    return true;
}

bool ms_code_finish(const std::string& clientId, const std::string& code, const std::string& redirect, const std::string& verifier,
                    Account& a, std::string& err) {
    Json j;
    HttpResult r;
    if (!ms_token("grant_type=authorization_code&client_id=" + url_encode(clientId) + "&code=" + url_encode(code) +
                      "&redirect_uri=" + url_encode(redirect) + "&code_verifier=" + url_encode(verifier) + "&scope=" + url_encode(kMsScope),
                  j, r, err))
        return false;
    if (!r.ok()) return err = "Microsoft: " + j["error_description"].str(j["error"].str(r.err)), false;
    a.msRefresh = j["refresh_token"].str();
    a.type = AccType::Microsoft;
    return xbox_chain(j["access_token"].str(), a, err);
}

bool ms_refresh_if_needed(const std::string& clientId, Account& a, std::string& err) {
    if (a.type != AccType::Microsoft || (a.mcExpires - now_s() > 300 && !a.mcToken.empty())) return true;
    if (a.msRefresh.empty() || clientId.empty()) {
        err = "Microsoft oturumu süresi doldu; Hesaplar sayfasından yeniden giriş yap";
        return false;
    }
    Json j;
    HttpResult r;
    if (!ms_token("grant_type=refresh_token&client_id=" + url_encode(clientId) + "&refresh_token=" + url_encode(a.msRefresh) +
                      "&scope=" + url_encode(kMsScope),
                  j, r, err))
        return false;
    if (!r.ok()) {
        err = "Microsoft oturumu yenilenemedi; Hesaplar sayfasından yeniden giriş yap (" + j["error"].str(r.err) + ")";
        return false;
    }
    if (!j["refresh_token"].str().empty()) a.msRefresh = j["refresh_token"].str();
    return xbox_chain(j["access_token"].str(), a, err);
}

// ---- PhotonChat ----
bool pc_request(const std::string& address, const AccountStore& s, PcLink& out, std::string& err) {
    const std::string addr = trim(address);
    const std::size_t at = addr.find('@');
    out = PcLink{};
    out.code = trim(addr.substr(0, at));
    if (out.code.size() != 5 || out.code.find_first_not_of("0123456789") != std::string::npos) {
        err = "PhotonChat kodu 5 haneli olmalı (ör. 12345 ya da 12345@https://sunucu)";
        return false;
    }
    if (at != std::string::npos) {
        out.server = strip_slash(trim(addr.substr(at + 1)));
        if (out.server.rfind("https://", 0) != 0 && out.server.rfind("http://", 0) != 0) out.server = "https://" + out.server;
    } else {
        Json j;
        const HttpResult r = http_get(std::string(kPhotonBridge) + "/registry/lookup/" + out.code);
        if (r.status == 404) {
            err = "Bu kod PhotonChat köprüsünde kayıtlı değil; KOD@sunucu biçiminde yaz";
            return false;
        }
        if (!parse_body(r, j, err, "PhotonChat köprüsü") || !r.ok()) {
            if (err.empty()) err = "PhotonChat köprüsü: " + r.err;
            return false;
        }
        out.server = strip_slash(j["serverUrl"].str());
        if (out.server.empty()) {
            err = "PhotonChat köprüsü sunucu adresi vermedi";
            return false;
        }
    }
    Json u;
    HttpResult r = http_get(out.server + "/lookup/" + out.code);
    if (r.status == 404) {
        err = "Bu kodla çevrimiçi PhotonChat kullanıcısı bulunamadı (uygulama açık olmalı)";
        return false;
    }
    if (!parse_body(r, u, err, "PhotonChat") || !r.ok()) {
        if (err.empty()) err = "PhotonChat: " + r.err;
        return false;
    }
    out.ownerFip = clip(u["fipId"].str(), 128);
    out.ownerName = clip(u["name"].str(), 100);
    if (out.ownerFip.empty()) {
        err = "PhotonChat: kullanıcı kimliği alınamadı";
        return false;
    }
    const std::string body = "{\"requesterFipId\":\"" + json_escape(s.deviceFip) + "\",\"requesterName\":\"" +
                             json_escape(std::string(kLauncherName)) + "\",\"requesterServerUrl\":\"\",\"actor\":\"" +
                             json_escape(s.deviceFip) + "\"}";
    r = http_post(out.server + "/device-link/" + url_encode(out.ownerFip), body, "application/json");
    if (r.status == 403) {
        err = "Bu cihaz PhotonChat hesabı tarafından engellenmiş";
        return false;
    }
    if (r.status == 429) {
        err = "PhotonChat hesabında çok fazla bekleyen istek var";
        return false;
    }
    if (!r.ok()) {
        err = "PhotonChat bağlantı isteği: " + (r.err.empty() ? std::string("bağlantı kurulamadı") : r.err);
        return false;
    }
    return true;
}

bool pc_verify(const PcLink& l, const AccountStore& s, const std::string& code, bool& ok, int& attempts, std::string& err) {
    ok = false;
    attempts = 0;
    const std::string c = trim(code);
    if (c.empty() || c.size() > 32) {
        err = "Kodu yaz";
        return false;
    }
    const std::string body = "{\"requesterFipId\":\"" + json_escape(s.deviceFip) + "\",\"code\":\"" + json_escape(c) +
                             "\",\"actor\":\"" + json_escape(s.deviceFip) + "\",\"deviceId\":\"" + json_escape(s.deviceId) + "\"}";
    Json j;
    const HttpResult r = http_post(l.server + "/device-link/" + url_encode(l.ownerFip) + "/verify", body, "application/json");
    if (r.status == 404) {
        err = "Bekleyen istek bulunamadı (reddedilmiş ya da süresi dolmuş olabilir); yeniden istek gönder";
        return false;
    }
    if (!parse_body(r, j, err, "PhotonChat doğrulama") || !r.ok()) {
        if (err.empty()) err = "PhotonChat doğrulama: " + r.err;
        return false;
    }
    ok = j["ok"].type == Json::Bool && j["ok"].b;
    attempts = static_cast<int>(j["attempts"].num(0));
    return true;
}

} // namespace hl
