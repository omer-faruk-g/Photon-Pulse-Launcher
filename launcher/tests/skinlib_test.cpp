// skinlib_test.cpp — v3.5 Görünüm stüdyosu (ağ yok): base64, Mojang textures özelliği, MineSkin v2 yanıtı,
// Microsoft profil yanıtı, multipart gövdesi, yerel kütüphane + imzalı doku önbelleği, PPL pelerinleri, look.properties.
// Derleme: launcher CMake hedefi skinlib_test (tools/build_launcher.ps1 / build_launcher.sh çalıştırır).
#include <cstdio>
#include <string>

#include "skinlib.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

int main() {
    // RFC 4648 test vektörleri
    check(base64_encode("") == "" && base64_encode("f") == "Zg==" && base64_encode("fo") == "Zm8=" &&
              base64_encode("foo") == "Zm9v" && base64_encode("foobar") == "Zm9vYmFy",
          "base64 kodlama (RFC 4648)");
    check(base64_decode("Zm9vYmFy") == "foobar" && base64_decode("Zm9vYg==") == "foob" && base64_decode("Zm9v\nYmE=") == "fooba",
          "base64 cozme (dolgu, satir sonu)");
    std::string bin;
    for (int i = 0; i < 256; ++i) bin += static_cast<char>(i);
    check(base64_decode(base64_encode(bin)) == bin, "base64 ikili gidis-donus");

    check(mojang_texture_url("http://textures.minecraft.net/texture/AbC123") == "https://textures.minecraft.net/texture/AbC123",
          "doku adresi https'e cevrilir");
    check(mojang_texture_url("https://evil.example/texture/abc").empty() &&
              mojang_texture_url("https://textures.minecraft.net/texture/ab/../x").empty() &&
              mojang_texture_url("https://textures.minecraft.net/texture/").empty(),
          "yabanci/bozuk doku adresi reddedilir");

    const std::string tex = base64_encode(
        "{\"timestamp\":1,\"profileName\":\"Ornek\",\"textures\":{\"SKIN\":{\"url\":\"http://textures.minecraft.net/texture/"
        "abc123\",\"metadata\":{\"model\":\"slim\"}},\"CAPE\":{\"url\":\"http://textures.minecraft.net/texture/def456\"}}}");
    TexInfo ti;
    std::string err;
    check(parse_textures_value(tex, ti, err) && ti.slim && ti.skinUrl == "https://textures.minecraft.net/texture/abc123" &&
              ti.capeUrl == "https://textures.minecraft.net/texture/def456",
          "textures ozelligi: skin, slim, pelerin");
    check(!parse_textures_value(base64_encode("{\"textures\":{}}"), ti, err), "skinsiz profil hata verir");

    std::string value, sig;
    check(parse_session_profile("{\"id\":\"x\",\"name\":\"y\",\"properties\":[{\"name\":\"textures\",\"value\":\"" + tex +
                                    "\",\"signature\":\"SIG\"}]}",
                                value, sig, err) &&
              value == tex && sig == "SIG",
          "sessionserver profil yaniti");

    // MineSkin v2 /v2/generate yanıtı (docs.mineskin.org "V2 Changes" örneğindeki alanlar)
    SignedTexture st;
    int retry = 0;
    const std::string ok =
        "{\"success\":true,\"skin\":{\"uuid\":\"u\",\"visibility\":\"unlisted\",\"variant\":\"slim\",\"name\":\"n\","
        "\"texture\":{\"data\":{\"value\":\"VAL\",\"signature\":\"SIG\"},\"hash\":{\"skin\":\"h\"},"
        "\"url\":{\"skin\":\"https://textures.minecraft.net/texture/0a1b2c\"}}},"
        "\"rateLimit\":{\"next\":{\"absolute\":1,\"relative\":0},\"delay\":{\"millis\":2000,\"seconds\":2}}}";
    check(parse_mineskin_response(200, ok, st, retry, err) && st.value == "VAL" && st.signature == "SIG" && st.slim &&
              st.url == "https://textures.minecraft.net/texture/0a1b2c" && st.source == "mineskin" && st.valid(),
          "MineSkin basarili yanit");
    check(!parse_mineskin_response(429, "{\"success\":false,\"rateLimit\":{\"next\":{\"relative\":3500}}}", st, retry, err) &&
              retry == 3500,
          "MineSkin 429: bekleme suresi okunur");
    check(!parse_mineskin_response(400, "{\"success\":false,\"errors\":[{\"code\":\"invalid_image\",\"message\":\"Bad image\"}]}",
                                   st, retry, err) &&
              retry == 0 && err.find("Bad image") != std::string::npos,
          "MineSkin hata mesaji kullaniciya iletilir");

    std::string skinUrl;
    bool slim = false;
    std::vector<MsCape> capes;
    check(parse_msa_profile("{\"id\":\"i\",\"name\":\"n\",\"skins\":[{\"id\":\"s\",\"state\":\"ACTIVE\",\"url\":"
                            "\"http://textures.minecraft.net/texture/aa\",\"variant\":\"SLIM\"}],\"capes\":[{\"id\":\"c1\","
                            "\"state\":\"ACTIVE\",\"url\":\"http://textures.minecraft.net/texture/bb\",\"alias\":\"Migrator\"},"
                            "{\"id\":\"c2\",\"state\":\"INACTIVE\",\"url\":\"http://textures.minecraft.net/texture/cc\",\"alias\":\"Vanilla\"}]}",
                            skinUrl, slim, capes, err) &&
              slim && skinUrl == "https://textures.minecraft.net/texture/aa" && capes.size() == 2 && capes[0].active &&
              !capes[1].active && capes[1].alias == "Vanilla",
          "Microsoft profil: aktif skin ve pelerinler");

    const std::string png("\x89PNG\r\n\x1a\n\0\x01", 10);
    const std::string mp = multipart_body({{"variant", "slim"}, {"visibility", "unlisted"}}, "file", "skin.png", png, "BND");
    check(mp.find("--BND\r\nContent-Disposition: form-data; name=\"variant\"\r\n\r\nslim\r\n") == 0 &&
              mp.find("name=\"file\"; filename=\"skin.png\"\r\nContent-Type: image/png\r\n\r\n" + png + "\r\n--BND--\r\n") !=
                  std::string::npos,
          "multipart govdesi (ikili PNG korunur)");

    // Kütüphane + imzalı doku önbelleği (geçici .minecraft)
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path() / "ppl_skinlib_test";
    fs::remove_all(tmp, ec);
    const std::string mc = U(tmp);
    std::string sha1, sha2;
    check(skin_store(mc, png, "Birinci", sha1, err) && sha1 == sha256_bytes(png) && fs::exists(skins_dir(mc) / (sha1 + ".png")),
          "kutuphaneye yazildi");
    check(skin_store(mc, png + "x", "Ikinci", sha2, err) && skin_library(mc).size() == 2, "iki skin listelenir");
    check(skin_store(mc, png, "", sha1, err) && skin_library(mc).size() == 2, "ayni icerik tekrar saklanmaz");
    bool labelKept = false;
    for (const auto& it : skin_library(mc)) labelKept |= it.sha256 == sha1 && it.label == "Birinci";
    check(labelKept, "bos ad mevcut adi korur");
    check(signed_save(mc, sha1, st), "imzali doku kaydedildi");
    SignedTexture back;
    check(signed_load(mc, sha1, back) && back.value == "VAL" && back.url == st.url && back.slim, "imzali doku geri okundu");
    bool flagged = false;
    for (const auto& it : skin_library(mc)) flagged |= it.sha256 == sha1 && it.signedReady;
    check(flagged, "kutuphane imzali durumunu gosterir");
    check(!signed_load(mc, "../../etc", back) && !signed_save(mc, "zz", st), "gecersiz ozet reddedilir");
    check(skin_remove(mc, sha1) && skin_library(mc).size() == 1 && !signed_load(mc, sha1, back), "skin ve imzasi silindi");
    fs::remove_all(tmp, ec);

    // PPL pelerinleri
    check(ppl_cape_count() >= 4, "en az 4 PPL pelerini");
    bool allOk = true;
    for (int i = 0; i < ppl_cape_count(); ++i) {
        std::uint8_t px[kCapeW * kCapeH * 4];
        ppl_cape_pixels(i, px);
        auto alpha = [&](int x, int y) { return px[(y * kCapeW + x) * 4 + 3]; };
        allOk &= alpha(1, 1) == 255 && alpha(10, 16) == 255 && alpha(12, 1) == 255 && alpha(30, 10) == 255;  // dış, iç, elytra
        allOk &= alpha(0, 0) == 0 && alpha(50, 25) == 0;  // kullanılmayan bölge saydam
        allOk &= ppl_cape_index(std::string("ppl:") + ppl_cape_key(i)) == i;
    }
    check(allOk, "pelerin dokulari vanilla yerlesiminde ve anahtarlar eslesiyor");
    check(ppl_cape_index("") == -1 && ppl_cape_index("ppl:yok") == -1 && ppl_cape_index("mojang:x") == -1, "bilinmeyen pelerin");

    LookFile lf;
    lf.cape = true, lf.skinUrl = "http://textures.minecraft.net/texture/0a1b", lf.model = "slim";
    const std::string props = look_properties(lf);
    check(props.find("cape=true\n") != std::string::npos &&
              props.find("skinUrl=https://textures.minecraft.net/texture/0a1b\n") != std::string::npos &&
              props.find("model=slim\n") != std::string::npos && props.find("srBridge=true\n") != std::string::npos,
          "look.properties");
    lf.skinUrl = "https://evil.example/x.png";
    check(look_properties(lf).find("skinUrl=\n") != std::string::npos, "yabanci adres look.properties'e yazilmaz");

    std::printf("%s (%d hata)\n", g_fail ? "skinlib_test BASARISIZ" : "skinlib: tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}
