// guard_test.cpp — v6.3 PPL Guard launcher tarafı: pplg JSON satırlarının rapora işlenmesi (YARA + Defender aynı
// dosyada tek kart, zararlı üstte), karantina ekle/geri yükle/sil döngüsü ve kimlik doğrulaması.
#include <cstdio>
#include <fstream>
#include <string>

#include "guard.h"
#include "json.h"
#include "quarantine.h"
#include "sha256.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static std::string json_escape_q(const std::string& v) { return "\"" + json_escape(v) + "\""; }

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
    const std::string h64(64, 'a');
    check(guard_vt_url(h64) == "https://www.virustotal.com/gui/file/" + h64, "VirusTotal adresi");
    // v6.4 negatif: özet olmayan değer adrese eklenmez (sahte "sha256" ile başka bir sayfa açılamaz).
    check(guard_vt_url("ab12").empty() && guard_vt_url(std::string(63, 'a') + "/").empty() &&
              guard_vt_url(std::string(64, 'g')).empty(), "VT: 64 hex olmayan ozet reddedildi");

    // v6.4 negatif: hedef dışı bulgu (sahte clamscan satırı, ".." ile kaçış) karta dönüşmez; Karantina/Sil yalnızca
    // hedefin içindeki sıradan dosyada mümkündür.
    {
        const fs::path t = fs::temp_directory_path() / "ppl_guard_hedef";
        std::error_code e;
        fs::remove_all(t, e);
        fs::create_directories(t / "mods");
        std::ofstream(t / "mods" / "a.jar", std::ios::binary) << "x";
        std::ofstream(t / "disarida.txt", std::ios::binary) << "korunmali";
        GuardReport g;
        g.targets.push_back(U(t / "mods"));
        auto fnd = [&](const std::string& path) {
            return std::string(R"({"ev":"finding","engine":"clamav","level":"malware","threat":"X","path":)") + json_escape_q(path) + "}";
        };
        guard_apply_line(g, fnd(U(t / "mods" / "a.jar")));
        guard_apply_line(g, fnd(U(t / "disarida.txt")));
        guard_apply_line(g, fnd(U(t / "mods") + "/../disarida.txt"));
        guard_apply_line(g, fnd(U(t / "mods") + "/x.jar\n" + U(t / "disarida.txt")));
        guard_apply_line(g, fnd("/etc/passwd"));
        check(g.findings.size() == 1 && g.findings[0].path == U(t / "mods" / "a.jar"), "hedef disi / '..' / satir sonu iceren bulgular atildi");
        std::string why;
        check(guard_path_actionable(g, U(t / "mods" / "a.jar"), &why), "hedefteki sıradan dosya: islem izinli");
        check(!guard_path_actionable(g, U(t / "disarida.txt"), &why), "hedef disi dosya: Karantina/Sil reddedildi");
        check(!guard_path_actionable(g, U(t / "mods") + "/../disarida.txt", &why), "'..' ile hedef disi: reddedildi");
#ifndef _WIN32
        fs::create_symlink(t / "disarida.txt", t / "mods" / "bag.jar", e);
        check(!e && !guard_path_actionable(g, U(t / "mods" / "bag.jar"), &why), "hedefteki sembolik bag: reddedildi");
        fs::create_directory_symlink(t, t / "mods" / "dongu", e);
        check(!e && !guard_path_actionable(g, U(t / "mods" / "dongu" / "disarida.txt"), &why), "klasor bagi ile disari cikis: reddedildi");
#endif
        check(!guard_path_actionable(g, U(t / "mods" / "yok.jar"), &why), "olmayan dosya: reddedildi");
        GuardReport bos;
        check(!guard_path_actionable(bos, U(t / "mods" / "a.jar"), &why), "hedefsiz rapor: islem yok");
        fs::remove_all(t, e);
    }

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
    // v6.4 negatif: geri yükleme hedefinde (boşa çıkmış) sembolik bağ varsa üzerinden yazılmaz; .pplq değiştirilmişse
    // (SHA-256 tutmuyor) geri yüklenmez.
    {
        Sha256 hs;
        hs.update(body.data(), body.size());
        const std::string sha = hs.hex();
        check(quarantine_add(src, sha, "x", "malware", id, err, q), "ozetli karantina");
#ifndef _WIN32
        const fs::path hedef = tmp / "bag-hedefi.txt";
        fs::create_symlink(hedef, src, ec);
        check(!ec && !quarantine_restore(id, err, q) && !fs::exists(hedef), "bosa cikmis sembolik bag uzerinden geri yazilmadi");
        fs::remove(src, ec);
#endif
        {
            std::fstream f(q / (id + ".pplq"), std::ios::in | std::ios::out | std::ios::binary);
            f.seekp(3);
            f.put('\x00');
        }
        check(!quarantine_restore(id, err, q) && !fs::exists(src) && quarantine_list(q).size() == 1,
              "degistirilmis karantina kopyasi geri yuklenmedi (SHA-256)");
        check(quarantine_remove(id, err, q) && quarantine_list(q).empty(), "bozuk kopya kalici silindi");
        // index.json elle bozulsa da kimlik klasör dışına çıkamaz ve göreli asıl yol kabul edilmez.
        std::ofstream(q / "index.json") << R"({"items":[{"id":"../../../../tmp/x","orig":"/tmp/a"},)"
                                           R"({"id":"0123456789abcdef0123456789abcdef","orig":"goreli/yol.jar"}]})";
        check(quarantine_list(q).size() == 1, "index.json: gecersiz kimlik atlandi");
        check(!quarantine_restore("0123456789abcdef0123456789abcdef", err, q) && !fs::exists("goreli"), "goreli asil yol reddedildi");
        fs::remove(q / "index.json", ec);
        std::ofstream(src, std::ios::binary) << body;  // karantinaya giden dosya, son adım için yeniden
    }
    check(quarantine_add(src, "aa", "x", "suspicious", id, err, q) && quarantine_remove(id, err, q), "kalici sil");
    check(quarantine_list(q).empty() && !fs::exists(src), "silindi");
    fs::remove_all(tmp, ec);

    {   // v7.0 macOS karantina bilgi satırı: tehdit değil, hedef dışı yol yok sayılır
        GuardReport q;
        q.targets = {"/Users/a/mods"};
        guard_apply_line(q, R"({"ev":"info","kind":"quarantine","path":"/Users/a/mods/x.jar","origin":"Safari"})");
        guard_apply_line(q, R"({"ev":"info","kind":"quarantine","path":"/etc/disarida.jar","origin":"Safari"})");
        guard_apply_line(q, R"({"ev":"info","kind":"baska","path":"/Users/a/mods/y.jar"})");
        check(q.downloaded.size() == 1 && q.downloaded[0].second == "Safari" && q.findings.empty(),
              "macOS karantina: bilgi satiri, bulgu degil, hedef disi yok sayilir");
    }
    std::printf(g_fail ? "SONUC: %d HATA\n" : "SONUC: BASARILI\n", g_fail);
    return g_fail ? 1 : 0;
}
