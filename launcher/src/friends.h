// friends.h — v3.4 arkadaşlık sistemi: PhotonChat adresi (KOD@sunucu) ile istek ve 18 haneli davet kodu.
// İki launcher'ın birbirini bulması için bir arkadaş sunucusu gerekir ("hub"). Sunucu tarafı bu depoda değil;
// launcher yalnızca FriendHub arayüzünü kullanır. Uçların tanımı: docs/friend-hub-api.md.
// Adres launcher.json "friendHub" (boşsa arkadaş sunucusu kapalı: yerel liste, kod üretimi ve LAN paylaşımı yine çalışır).
// Arkadaş listesi sunucuda değil, şifreli accounts.bin içinde tutulur. Ağ çağrıları arka plan iş parçacığında.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "accounts.h"

namespace hl {

struct FriendRequest {
    std::string id;        // sunucunun istek kimliği
    std::string fromId;    // isteyen cihaz (fip_...)
    std::string fromName;  // isteyen oyuncu adı
};

// Arkadaşın paylaştığı (ya da bizim yayınladığımız) LAN dünyası.
struct SharedWorld {
    std::string  ownerId, ownerName;
    std::string  address;  // "ip:port" — Çok Oyunculu > Doğrudan Bağlan
    std::string  mc;       // Minecraft sürümü ("1.21.7")
    std::string  motd;
    std::int64_t since = 0;  // unix saniye
};

// v3.5: PPL oyuncularının birbirinin skin ve pelerinini görmesi için yayınlanan görünüm (PUT /ppl/v1/skin).
struct LookPublish {
    std::string name;    // Minecraft adı (sunucu adı ilk yayınlayan cihaza bağlar)
    std::string model;   // classic | slim
    std::string png;     // 64x64 PNG baytları; boşsa yayından kaldırılır (DELETE /ppl/v1/skin)
    std::string capeId;  // PPL pelerin anahtarı ("photon" ...) ya da boş
};
std::string look_publish_body(const LookPublish& l);  // JSON gövdesi (skin base64)

struct HubIdentity {
    std::string deviceId;  // fip_<16 hex>
    std::string secret;    // 64 hex cihaz anahtarı (ilk kayıtta sunucuya bağlanır)
    std::string name;      // etkin hesabın Minecraft adı
    std::vector<std::string> pcCodes;  // bağlı PhotonChat hesaplarının 5 haneli kodları (Yöntem A ile bulunabilmek için)
};

class FriendHub {
public:
    virtual ~FriendHub() = default;
    virtual bool configured() const = 0;
    // Yöntem A: PhotonChat adresine (KOD@sunucu ya da 5 haneli KOD) arkadaşlık isteği.
    virtual bool send_request(const std::string& pcAddress, std::string& err) = 0;
    virtual bool requests(std::vector<FriendRequest>& out, std::string& err) = 0;
    virtual bool respond(const std::string& requestId, bool accept, Friend& added, std::string& err) = 0;
    // Yöntem B: davet kodu. Sunucuya yalnızca SHA-256 özeti gider; kod tek kullanımlıktır.
    virtual bool invite_create(const std::string& codeHash, int ttlSec, std::string& err) = 0;
    virtual bool invite_revoke(const std::string& codeHash, std::string& err) = 0;
    virtual bool invite_redeem(const std::string& code, Friend& added, std::string& err) = 0;
    // Karşı tarafın bizi eklediği (onaylanan istek / kullanılan davet) arkadaşlar: iki taraf otomatik eklensin diye.
    virtual bool new_friends(std::vector<Friend>& out, std::string& err) = 0;
    // Arkadaşları kaldırma (sunucudaki bağ da silinir).
    virtual bool remove_friend(const std::string& friendId, std::string& err) = 0;
    // LAN dünyası duyurusu: onaylı arkadaşlara görünür. address boşsa yayından kaldırır.
    virtual bool publish_world(const SharedWorld& w, std::string& err) = 0;
    virtual bool friend_worlds(std::vector<SharedWorld>& out, std::string& err) = 0;
    // v3.5 görünüm yayını (herkese açık okunur: oyun içi mod GET /ppl/v1/skins?names=... ile arar).
    virtual bool publish_look(const LookPublish& l, std::string& err) = 0;
};

// url boşsa her çağrısı "arkadaş sunucusu ayarlı değil" hatası veren bir hub döner.
std::unique_ptr<FriendHub> make_friend_hub(const std::string& url, const HubIdentity& id);

// ---- Yerel liste yardımcıları (accounts.bin) ----
// Aynı kimlik varsa adı günceller, yoksa ekler. Eklendiyse true.
bool friend_upsert(AccountStore& s, const Friend& f);
bool friend_erase(AccountStore& s, const std::string& id);
// Süresi geçmiş kendi davet kodlarını atar (now: unix saniye). Değiştiyse true.
bool invites_prune(AccountStore& s, std::int64_t now);
// Cihaz anahtarı yoksa üretir (64 hex). Üretildiyse true (kaydedilmeli).
bool ensure_device_secret(AccountStore& s);

std::int64_t unix_now();

// Test için: sunucu yanıtlarını ayrıştıran yardımcılar.
bool parse_requests(const std::string& body, std::vector<FriendRequest>& out, std::string& err);
bool parse_friends(const std::string& body, std::vector<Friend>& out, std::string& err);
bool parse_worlds(const std::string& body, std::vector<SharedWorld>& out, std::string& err);

} // namespace hl
