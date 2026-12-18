// accounts.h — PPL hesapları: 5 tür, <mcDir>/photonpulse/accounts.bin (vault ile şifreli JSON).
//   Şifresiz   : yalnızca ad (çevrimdışı oturum)
//   Şifreli    : ad + yerel şifre (PBKDF2-HMAC-SHA256; şifre hiçbir yere gönderilmez)
//   Mail       : e-posta + ad + yerel şifre (e-posta gönderilmez; yalnızca kimlik/kurtarma etiketi)
//   Microsoft  : cihaz kodu girişi -> Xbox Live -> XSTS -> Minecraft hizmetleri (msa oturumu)
//   PhotonChat : PhotonChat hesabına cihaz bağlantısı (KOD@sunucu, uygulamada onay + doğrulama kodu)
// Ağ çağrıları yalnızca launcher'da, kullanıcı bir işlem başlattığında Job içinde yapılır; oyun sürecine girmez.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "launch.h"
#include "platform.h"

namespace hl {

class Job;

enum class AccType { Offline, Password, Mail, Microsoft, PhotonChat };
constexpr int kAccTypeCount = 5;
const char* acc_type_key(AccType t);    // "offline" | "password" | "mail" | "microsoft" | "photonchat"
const char* acc_type_label(AccType t);  // Türkçe gösterim adı (T() ile çevrilir)
AccType     acc_type_from(const std::string& key);

struct Account {
    std::string id;  // 16 hex, rastgele
    AccType     type = AccType::Offline;
    std::string name, uuid;  // Minecraft adı ve UUID (tiresiz)
    std::string email;
    std::string salt, hash;  // PBKDF2 (Şifreli / Mail)
    // Microsoft
    std::string msRefresh, mcToken, xuid;
    std::int64_t mcExpires = 0;  // unix saniye
    // PhotonChat
    std::string pcOwner, pcOwnerName, pcServer, pcCode;
    bool locked() const { return type == AccType::Password || type == AccType::Mail; }
};

// v3.4 arkadaş (karşı tarafın launcher cihaz kimliği ile). Liste yalnızca burada, şifreli accounts.bin içinde tutulur.
struct Friend {
    std::string  id;        // karşı cihazın kimliği (fip_<16 hex>)
    std::string  name;      // gösterilen ad (karşı tarafın Minecraft adı)
    std::string  via;       // "photonchat" | "invite"
    std::string  pcAddress; // PhotonChat ile eklendiyse KOD@sunucu
    std::int64_t addedAt = 0;  // unix saniye
};
// Bu cihazın oluşturduğu, henüz kullanılmamış davet kodu (tek kullanımlık, süreli).
struct OwnInvite {
    std::string  code;  // 18 karakter (yalnızca yerelde; sunucuda SHA-256 özeti)
    std::int64_t expires = 0;  // unix saniye
};

struct AccountStore {
    std::vector<Account> list;
    std::string          active;  // Account::id
    std::string          deviceFip, deviceId;  // PhotonChat cihaz kimliği (fip_<16 hex>), launcher başına bir kez
    std::string          deviceSecret;  // v3.4 arkadaş sunucusu cihaz anahtarı (64 hex); sunucuya yalnızca HTTPS ile gider
    std::string          mineskinKey;   // v6.2: MineSkin API anahtarı (launcher.json'da düz metin değil, burada şifreli)
    std::vector<Friend>    friends;
    std::vector<OwnInvite> invites;
    Account*       find(const std::string& id);
    const Account* active_account() const;
};

constexpr int kPbkdfIter = 100000;  // oyun içi hesap ekranı (Java PBKDF2WithHmacSHA256) aynı değeri kullanır

fs::path    accounts_path(const std::string& mcDir);  // <mcDir>/photonpulse/accounts.bin
bool        accounts_load(const fs::path& p, AccountStore& s, std::string& err);
bool        accounts_save(const fs::path& p, const AccountStore& s, std::string& err);
std::string accounts_to_json(const AccountStore& s);
bool        accounts_from_json(const std::string& text, AccountStore& s, std::string& err);
std::string random_hex(int bytes);

void set_password(Account& a, const std::string& pass);
bool check_password(const Account& a, const std::string& pass);
bool valid_email(const std::string& e);

// Oyuna giden oturum. Microsoft dışındaki türler çevrimdışı (legacy) oturumdur.
Auth account_auth(const Account& a, const std::string& clientId);

bool open_url(const std::string& url);  // varsayılan tarayıcı

// ---- Microsoft (OAuth 2.0 cihaz kodu) ----
struct MsDeviceCode {
    std::string deviceCode, userCode, verifyUrl, message;
    int         interval = 5, expiresIn = 900;
};
bool ms_device_start(const std::string& clientId, MsDeviceCode& out, std::string& err);
// Kullanıcı kodu girene kadar bekler (Job iptal edilebilir); ardından Xbox/Minecraft zinciriyle hesabı doldurur.
bool ms_device_finish(const std::string& clientId, const MsDeviceCode& dc, Account& a, Job& job, std::string& err);
// Minecraft belirteci bitmek üzereyse yeniler (refresh token ile). Gerek yoksa true.
bool ms_refresh_if_needed(const std::string& clientId, Account& a, std::string& err);

// ---- v7.4 tek tık Microsoft girişi: tarayıcı + http://localhost:<port> geri dönüşü + PKCE (RFC 7636) ----
// Etkin uygulama kimliği: launcher.json msClientId (kullanıcı kendi kimliğini yazdıysa), yoksa derlemeye gömülü PPL
// kimliği (-DPPL_MS_CLIENT_ID=...; CI'da depo sırrından). İkisi de yoksa "".
std::string ms_client_id(const std::string& cfgId);
std::string base64url(const std::uint8_t* d, std::size_t n);
std::string pkce_verifier();                               // 64 karakter
std::string pkce_challenge(const std::string& verifier);   // base64url(SHA-256)
std::string ms_authorize_url(const std::string& clientId, const std::string& redirect, const std::string& challenge,
                             const std::string& state);
// Tarayıcının yerel sunucuya getirdiği istek satırından kodu alır; state tutmazsa reddeder.
bool ms_parse_redirect(const std::string& requestLine, const std::string& state, std::string& code, std::string& err);
bool ms_code_finish(const std::string& clientId, const std::string& code, const std::string& redirect, const std::string& verifier,
                    Account& a, std::string& err);
// ms_loopback.cpp: dinleyiciyi açar, tarayıcıyı açar, en çok 5 dk bekler (Job iptal edilebilir), hesabı doldurur.
bool ms_browser_login(const std::string& clientId, Account& a, Job& job, std::string& err);

// ---- PhotonChat cihaz bağlantısı ----
constexpr const char* kPhotonBridge = "https://photon-chat.onrender.com";
struct PcLink {
    std::string server, code, ownerFip, ownerName;
};
// "12345@https://sunucu" ya da yalnızca "12345" (sunucu köprüden bulunur); sahibi arar ve bağlantı isteği gönderir.
bool pc_request(const std::string& address, const AccountStore& s, PcLink& out, std::string& err);
// Uygulamada onaylanınca gösterilen kod. ok=false ise attempts deneme sayısı (3'te sunucu cihazı engeller).
bool pc_verify(const PcLink& l, const AccountStore& s, const std::string& code, bool& ok, int& attempts, std::string& err);

} // namespace hl
