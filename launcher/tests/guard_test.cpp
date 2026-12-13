// guard_test.cpp — v6.3 PPL Guard launcher tarafı: pplg JSON satırlarının rapora işlenmesi (YARA + Defender aynı
// dosyada tek kart, zararlı üstte), karantina ekle/geri yükle/sil döngüsü ve kimlik doğrulaması.
#include <cstdio>
#include <fstream>
#include <string>

#include "guard.h"
#include "quarantine.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main() {
    GuardReport r;
    guard_apply_line(r, R"({"ev":"start","rules":17})");
    guard_apply_line(r, R"({"ev":"progress","files":3,"bytes":1000,"current":"/m/a.jar"})");
    guard_apply_line(r, R"({"ev":"finding","path":"/m/b.jar","level":"suspicious","engine":"yara","score":5,"sha256":"aa",)"
                        R"("rules":[{"rule":"PPLG_Encoded_PowerShell","level":"suspicious","score":5,"inner":"b.jar!/X.class"}]})");
    guard_apply_line(r, R"({"ev":"finding","path":"/m/c.jar","level":"malware","engine":"yara","score":0,"sha256":"cc",)"
                        R"("rules":[{"rule":"PPLG_Fractureiser_Markers","level":"malware","family":"Fractureiser"}]})");
    guard_apply_line(r, R"({"ev":"phase","name":"os"})");
    guard_apply_line(r, R"({"ev":"finding","path":"/m/b.jar","level":"malware","engine":"defender","threat":"Trojan:Java/X"})");
    guard_apply_line(r, "bozuk satir {");
    guard_apply_line(r, R"({"ev":"done","files":3,"bytes":1000,"malware":2,"suspicious":0,"osRan":true,"osEngine":"Microsoft Defender"})");
    check(r.sum.rules == 17, "start: kural sayisi");
    check(r.phase == "os", "phase: os");
    check(r.findings.size() == 2, "ayni dosya tek kart (YARA + Defender)");
    const GuardFinding* b = nullptr;
    for (const auto& f : r.findings)
        if (f.path == "/m/b.jar") b = &f;
    check(b && b->level == "malware" && b->engines.size() == 2 && b->threat == "Trojan:Java/X", "seviye yukseldi, iki motor");
    check(b && b->rules.size() == 1 && b->rules[0].inner == "b.jar!/X.class" && b->sha256 == "aa", "kural + ic yol + sha");
    check(r.findings[0].level == "malware" && r.findings[1].level == "malware", "zararlilar ustte");
    check(r.sum.done && r.sum.osRan && r.sum.malware == 2 && r.sum.osEngine == "Microsoft Defender", "done ozeti");
    check(guard_vt_url("ab12") == "https://www.virustotal.com/gui/file/ab12", "VirusTotal adresi");

    // Karantina döngüsü (geçici klasörde; gerçek veri klasörüne dokunulmaz).
    const fs::path tmp = fs::temp_directory_path() / "ppl_guard_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "mods");
    const fs::path q = tmp / "q";
    const fs::path src = tmp / "mods" / "kotu.jar";
    const std::string body = "PK\x03\x04 sahte jar icerigi dev/neko/nekoclient";
    std::ofstream(src, std::ios::binary) << body;
    std::string id, err;
    check(quarantine_add(src, "aa", "PPLG_Fractureiser_Markers", "malware", id, err, q), "karantinaya al");
    check(id.size() == 32 && !fs::exists(src), "kimlik 32 hex, asil dosya kalkti");
    bool plain = false;
    for (const auto& e : fs::directory_iterator(q))
        if (e.path().extension() == ".pplq") plain = slurp(e.path()).find("nekoclient") != std::string::npos;
    check(!plain, "karantina kopyasi duz metin degil (XOR)");
    auto list = quarantine_list(q);
    check(list.size() == 1 && list[0].threat == "PPLG_Fractureiser_Markers" && list[0].size == static_cast<long long>(body.size()),
          "liste: tehdit + boyut");
    check(!quarantine_restore("../../etc/passwd", err, q), "gecersiz kimlik reddedildi");
    std::ofstream(src, std::ios::binary) << "yeni";
    check(!quarantine_restore(id, err, q), "hedefte dosya varken geri yukleme reddedildi");
    fs::remove(src, ec);
    check(quarantine_restore(id, err, q) && slurp(src) == body, "geri yukle: baytlar ayni");
    check(quarantine_list(q).empty(), "geri yuklenince listeden cikti");
    check(quarantine_add(src, "aa", "x", "suspicious", id, err, q) && quarantine_remove(id, err, q), "kalici sil");
    check(quarantine_list(q).empty() && !fs::exists(src), "silindi");
    fs::remove_all(tmp, ec);

    std::printf(g_fail ? "SONUC: %d HATA\n" : "SONUC: BASARILI\n", g_fail);
    return g_fail ? 1 : 0;
}
