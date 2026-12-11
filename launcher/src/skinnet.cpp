// skinnet.cpp — bkz. skinnet.h.
#include "skinnet.h"

#include <chrono>
#include <thread>

#include "job.h"
#include "json.h"
#include "net.h"

namespace hl {
namespace {

constexpr const char* kMineSkin = "https://api.mineskin.org/v2/generate";
constexpr const char* kMcProfile = "https://api.minecraftservices.com/minecraft/profile";

bool is_png(const std::string& b) { return b.size() > 8 && b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0; }

bool download_texture(const std::string& url, std::string& png, std::string& err) {
    const std::string u = mojang_texture_url(url);
    if (u.empty()) return err = "Beklenmeyen doku adresi: " + url, false;
    const HttpResult r = http_get(u);
    if (!r.ok()) return err = "Skin indirilemedi: " + r.err, false;
    if (!is_png(r.body)) return err = "İndirilen dosya PNG değil", false;
    png = r.body;
    return true;
}

std::vector<std::string> bearer(const Account& a) { return {"Authorization: Bearer " + a.mcToken}; }

bool need_msa(const Account& a, std::string& err) {
    if (a.type != AccType::Microsoft || a.mcToken.empty()) return err = "Bu işlem için Microsoft hesabı gerekli", false;
    return true;
}

} // namespace

bool mojang_skin_by_name(const std::string& name, std::string& png, bool& slim, std::string& err) {
    if (name.size() < 3 || name.size() > 16 || name.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
        return err = "Geçersiz kullanıcı adı (3-16, harf/rakam/_)", false;
    HttpResult r = http_get("https://api.mojang.com/users/profiles/minecraft/" + name);
    if (r.status == 404 || r.status == 204) return err = "Bu adla bir Minecraft hesabı bulunamadı: " + name, false;
    if (!r.ok()) return err = "Mojang'a ulaşılamadı: " + r.err, false;
    Json j;
    if (!json_parse(r.body, j, &err)) return false;
    const std::string id = j["id"].str();
    if (id.size() != 32) return err = "Mojang yanıtında UUID yok", false;
    r = http_get("https://sessionserver.mojang.com/session/minecraft/profile/" + id);
    if (!r.ok()) return err = "Profil alınamadı: " + r.err, false;
    std::string value, sig;
    if (!parse_session_profile(r.body, value, sig, err)) return false;
    TexInfo t;
    if (!parse_textures_value(value, t, err)) return false;
    slim = t.slim;
    return download_texture(t.skinUrl, png, err);
}

bool mineskin_generate(const std::string& png, bool slim, const std::string& apiKey, const std::string& name,
                       SignedTexture& out, Job& job, std::string& err) {
    if (!is_png(png)) return err = "Skin PNG değil", false;
    const std::string boundary = "----PPLBoundary" + sha256_bytes(png).substr(0, 24);
    std::vector<std::pair<std::string, std::string>> fields = {
        {"variant", slim ? "slim" : "classic"}, {"visibility", "unlisted"}};
    if (!name.empty()) fields.push_back({"name", name.substr(0, 20)});
    const std::string body = multipart_body(fields, "file", "skin.png", png, boundary);
    std::vector<std::string> h = {"Accept: application/json"};  // User-Agent: net.cpp (PhotonPulseLauncher/3.5)
    if (!apiKey.empty()) h.push_back("Authorization: Bearer " + apiKey);
    for (int attempt = 0; attempt < 3; ++attempt) {
        job.stage(attempt ? "MineSkin: yeniden deneniyor" : "MineSkin: imzalı doku oluşturuluyor");
        const HttpResult r = http_post(kMineSkin, body, "multipart/form-data; boundary=" + boundary, h);
        if (r.status == 0) return err = "MineSkin'e ulaşılamadı: " + r.err, false;
        int retryMs = 0;
        if (parse_mineskin_response(r.status, r.body, out, retryMs, err)) return true;
        if (retryMs <= 0 || retryMs > 60000) return false;
        for (int waited = 0; waited < retryMs; waited += 100) {
            if (job.cancel) return err = "İptal edildi", false;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    return false;
}

bool msa_profile(const Account& a, std::string& skinUrl, bool& slim, std::vector<MsCape>& capes, std::string& err) {
    if (!need_msa(a, err)) return false;
    const HttpResult r = http_get(kMcProfile, bearer(a));
    if (r.status == 401) return err = "Microsoft oturumu geçersiz; Hesaplar sayfasından yeniden giriş yap", false;
    if (!r.ok()) return err = "Profil alınamadı: " + r.err, false;
    return parse_msa_profile(r.body, skinUrl, slim, capes, err);
}

bool msa_upload_skin(const Account& a, const std::string& png, bool slim, std::string& err) {
    if (!need_msa(a, err)) return false;
    if (!is_png(png)) return err = "Skin PNG değil", false;
    const std::string boundary = "----PPLBoundary" + sha256_bytes(png).substr(0, 24);
    const std::string body = multipart_body({{"variant", slim ? "slim" : "classic"}}, "file", "skin.png", png, boundary);
    const HttpResult r = http_post(std::string(kMcProfile) + "/skins", body, "multipart/form-data; boundary=" + boundary, bearer(a));
    if (r.status == 401) return err = "Microsoft oturumu geçersiz; Hesaplar sayfasından yeniden giriş yap", false;
    if (r.status == 429) return err = "Mojang çok fazla istek dedi; biraz sonra tekrar dene", false;
    if (!r.ok()) return err = "Skin yüklenemedi: " + r.err, false;
    return true;
}

bool msa_set_cape(const Account& a, const std::string& capeId, std::string& err) {
    if (!need_msa(a, err)) return false;
    const std::string url = std::string(kMcProfile) + "/capes/active";
    const HttpResult r = capeId.empty() ? http_send("DELETE", url, "", "", bearer(a))
                                        : http_send("PUT", url, "{\"capeId\":\"" + json_escape(capeId) + "\"}",
                                                    "application/json", bearer(a));
    if (!r.ok()) return err = "Pelerin değiştirilemedi: " + r.err, false;
    return true;
}

bool msa_signed_texture(const Account& a, SignedTexture& out, std::string& err) {
    if (!need_msa(a, err)) return false;
    const HttpResult r = http_get("https://sessionserver.mojang.com/session/minecraft/profile/" + a.uuid + "?unsigned=false");
    if (!r.ok()) return err = "İmzalı profil alınamadı: " + r.err, false;
    out = SignedTexture{};
    if (!parse_session_profile(r.body, out.value, out.signature, err)) return false;
    TexInfo t;
    if (!parse_textures_value(out.value, t, err)) return false;
    out.url = t.skinUrl, out.slim = t.slim, out.source = "microsoft";
    return out.valid() || (err = "Profilde imza yok", false);
}

} // namespace hl
