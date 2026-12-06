// viaproto_test.cpp — ViaFabricPlus settings.json düzenlemesi (via_patch) ve dosya gidiş-dönüşü.
// Derleme: launcher CMake hedefi viaproto_test (tools/build_launcher.ps1 / build_launcher.sh çalıştırır).
#include <cstdio>
#include <string>

#include "viaproto.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

int main() {
    const std::string full =
        "{\n  \"general\": {\n    \"save-selected-protocol-version\": true\n  },\n"
        "  \"selected-protocol-version\": \"1.21.7-1.21.8\"\n}";
    const std::string p1 = via_patch(full, "1.8.x");
    check(p1.find("\"selected-protocol-version\": \"1.8.x\"") != std::string::npos, "var olan deger degisir");
    check(p1.find("\"save-selected-protocol-version\": true") != std::string::npos, "diger ayarlar korunur");
    check(p1.find("1.21.7-1.21.8") == std::string::npos, "eski deger kalmaz");

    const std::string noKey = "{\n  \"general\": {}\n}";
    const std::string p2 = via_patch(noKey, "1.20.3-1.20.4");
    check(p2.find("\"selected-protocol-version\": \"1.20.3-1.20.4\",") != std::string::npos, "anahtar yoksa virgulle eklenir");
    check(p2.find("\"general\": {}") != std::string::npos, "eklemede icerik korunur");

    check(via_patch("{}", "1.12.2") == "{\n  \"selected-protocol-version\": \"1.12.2\"\n}", "bos nesne: virgulsuz");
    check(via_patch("", "1.12.2") == "{\n  \"selected-protocol-version\": \"1.12.2\"\n}\n", "dosya yok: yeni nesne");

    // Kaçışlı tırnak içeren eski değer doğru atlanır
    const std::string esc = "{\"selected-protocol-version\": \"a\\\"b\", \"x\": 1}";
    check(via_patch(esc, "1.19.4") == "{\"selected-protocol-version\": \"1.19.4\", \"x\": 1}", "kacisli deger");

    // Dosya gidiş-dönüşü (geçici klasör)
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "viaproto_test";
    fs::remove_all(dir, ec);
    std::string err;
    check(via_read(dir).empty(), "dosya yokken okuma bos");
    check(via_write(dir, "1.16.4-1.16.5", err), "yazma (klasor olusturur)");
    check(via_read(dir) == "1.16.4-1.16.5", "geri okuma");
    check(via_write(dir, "1.21.7-1.21.8", err) && via_read(dir) == "1.21.7-1.21.8", "ikinci yazma");
    check(!via_installed(dir), "jar yokken kurulu degil");
    fs::create_directories(dir / "mods", ec);
    std::FILE* f = std::fopen((dir / "mods" / "ViaFabricPlus-4.2.5.jar").string().c_str(), "wb");
    if (f) std::fclose(f);
    check(via_installed(dir), "jar varken kurulu");
    fs::remove_all(dir, ec);

    for (int i = 0; i < kProtoCount; ++i) check(kProtoOptions[i].name[0] != 0, kProtoOptions[i].label);
    std::printf("%s\n", g_fail ? "BASARISIZ" : "viaproto: tum testler gecti");
    return g_fail ? 1 : 0;
}
