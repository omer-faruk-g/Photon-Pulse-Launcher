// skinlib.h — v3.5 Görünüm stüdyosu: skin kütüphanesi (yerel önbellek), PPL pelerinleri, Mojang doku özelliği
// çözümleme, MineSkin imzalı doku önbelleği ve modun okuduğu look.properties. Bu dosyadaki işlevler ağ kullanmaz
// (ağ: skinnet.h). Yalnızca launcher'da çalışır; oyun sürecine hiçbir şey eklemez.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "platform.h"

namespace hl {

// ---- Yardımcılar ----
std::string base64_decode(const std::string& in);  // geçersiz karakterler atlanır (Mojang/MineSkin değerleri)
std::string base64_encode(const std::string& in);
// http(s)://textures.minecraft.net/texture/<hex> ise https biçimini döner; değilse boş.
std::string mojang_texture_url(const std::string& url);
// multipart/form-data gövdesi: metin alanları + tek PNG dosyası.
std::string multipart_body(const std::vector<std::pair<std::string, std::string>>& fields, const std::string& fileField,
                           const std::string& fileName, const std::string& fileBytes, const std::string& boundary);

// Mojang "textures" özelliğinin (base64 JSON) çözümlenmiş hali.
struct TexInfo {
    std::string skinUrl, capeUrl;
    bool        slim = false;
};
bool parse_textures_value(const std::string& b64, TexInfo& out, std::string& err);
// sessionserver profil yanıtından textures özelliği (value + signature).
bool parse_session_profile(const std::string& body, std::string& value, std::string& signature, std::string& err);

// ---- İmzalı doku (MineSkin ya da Microsoft hesabı) ----
struct SignedTexture {
    std::string value, signature;  // Mojang imzalı "textures" özelliği
    std::string url;               // https://textures.minecraft.net/texture/<hash>
    std::string source;            // "mineskin" | "microsoft"
    bool        slim = false;
    bool valid() const { return !value.empty() && !signature.empty() && !mojang_texture_url(url).empty(); }
};
std::string signed_to_json(const SignedTexture& t);
bool        signed_from_json(const std::string& text, SignedTexture& t);
// MineSkin v2 /v2/generate yanıtı. Başarısızsa retryMs > 0 ise o kadar bekleyip tekrar denenebilir (429).
bool parse_mineskin_response(int status, const std::string& body, SignedTexture& out, int& retryMs, std::string& err);

// Microsoft profilindeki Mojang pelerinleri (/minecraft/profile).
struct MsCape {
    std::string id, alias, url;
    bool        active = false;
};
bool parse_msa_profile(const std::string& body, std::string& skinUrl, bool& slim, std::vector<MsCape>& capes,
                       std::string& err);

// ---- Yerel kütüphane: <mcDir>/photonpulse/skins/<sha256>.png (+ .signed.json, index.json adları) ----
struct SkinItem {
    std::string sha256, label;
    fs::path    png;
    bool        signedReady = false;  // imzalı doku önbellekte
};
fs::path              skins_dir(const std::string& mcDir);
std::vector<SkinItem> skin_library(const std::string& mcDir);  // en yeni önce
// PNG baytlarını kütüphaneye yazar (aynı içerik bir kez saklanır). Dönen sha256 içerik özetidir.
bool skin_store(const std::string& mcDir, const std::string& png, const std::string& label, std::string& sha, std::string& err);
bool skin_remove(const std::string& mcDir, const std::string& sha);
bool signed_load(const std::string& mcDir, const std::string& sha, SignedTexture& t);
bool signed_save(const std::string& mcDir, const std::string& sha, const SignedTexture& t);
std::string sha256_bytes(const std::string& data);

// ---- PPL pelerinleri: özgün, kodla çizilen 64x32 dokular (dosya/varlık gerekmez) ----
constexpr int kCapeW = 64, kCapeH = 32;
int         ppl_cape_count();
const char* ppl_cape_key(int i);   // "photon", "zumrut", ... (launcher.json capeId: "ppl:<anahtar>")
const char* ppl_cape_name(int i);  // Türkçe ad (T() ile çevrilir)
int         ppl_cape_index(const std::string& capeId);  // yoksa -1
void        ppl_cape_pixels(int i, std::uint8_t out[kCapeW * kCapeH * 4]);

// ---- Mod ayarı: <gameDir>/hybridengine/look.properties ----
struct LookFile {
    bool        cape = false;      // cape.png yerel oyuncuya uygulanır
    std::string skinUrl;           // imzalı doku adresi (SkinsRestorer köprüsü); boşsa köprü kapalı
    std::string model = "classic"; // classic | slim
    bool        srBridge = true;   // SkinsRestorer sunucularında "/skin url" otomatik gönderilsin
    std::string hub;               // arkadaş sunucusu (https); doluysa mod PPL oyuncularının görünümünü arar
};
std::string look_properties(const LookFile& f);

} // namespace hl
