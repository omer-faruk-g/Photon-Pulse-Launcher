// pplg_test.cpp — PPL Guard birim testleri. Gerçek zararlı yazılım kullanılmaz: zararlıların İZLERİNİ taşıyan
// zararsız sahte .class/.jar dosyaları test sırasında bellekte üretilir.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "os_engine.h"
#include "report.h"
#include "scan.h"
#include "zipwalk.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace pplg;

static int g_fail = 0;
static bool is_apple() {
#ifdef __APPLE__
    return true;
#else
    return false;
#endif
}

static void check(bool ok, const char* what) {
    if (!ok) ++g_fail;
    std::printf("[%s] %s\n", ok ? "OK" : "HATA", what);
}

// ---- Küçük zip yazıcı (stored ya da deflate) ----
struct ZipFile {
    std::string name, data;
    bool deflate = false;
    std::uint32_t fakeUsize = 0;  // 0 değilse merkezi dizinde bu boyut yazılır (bomba testi)
};
static void w16(std::string& s, unsigned v) { s += char(v & 0xFF), s += char((v >> 8) & 0xFF); }
static void w32(std::string& s, unsigned v) { w16(s, v & 0xFFFF), w16(s, v >> 16); }
static std::string raw_deflate(const std::string& d) {
    int n = 0;
    unsigned char* z = stbi_zlib_compress(reinterpret_cast<unsigned char*>(const_cast<char*>(d.data())), int(d.size()), &n, 8);
    std::string out(reinterpret_cast<char*>(z) + 2, std::size_t(n - 6));  // zlib başlığı (2) ve adler32 (4) atılır
    STBIW_FREE(z);
    return out;
}
static std::string make_zip(const std::vector<ZipFile>& files) {
    std::string body, cd;
    for (const ZipFile& f : files) {
        const std::string c = f.deflate ? raw_deflate(f.data) : f.data;
        const unsigned usize = f.fakeUsize ? f.fakeUsize : unsigned(f.data.size());
        const unsigned off = unsigned(body.size());
        w32(body, 0x04034b50), w16(body, 20), w16(body, 0), w16(body, f.deflate ? 8 : 0), w32(body, 0), w32(body, 0);
        w32(body, unsigned(c.size())), w32(body, usize), w16(body, unsigned(f.name.size())), w16(body, 0);
        body += f.name + c;
        w32(cd, 0x02014b50), w16(cd, 20), w16(cd, 20), w16(cd, 0), w16(cd, f.deflate ? 8 : 0), w32(cd, 0), w32(cd, 0);
        w32(cd, unsigned(c.size())), w32(cd, usize), w16(cd, unsigned(f.name.size())), w16(cd, 0), w16(cd, 0);
        w16(cd, 0), w16(cd, 0), w32(cd, 0), w32(cd, off);
        cd += f.name;
    }
    std::string eocd;
    w32(eocd, 0x06054b50), w16(eocd, 0), w16(eocd, 0), w16(eocd, unsigned(files.size())), w16(eocd, unsigned(files.size()));
    w32(eocd, unsigned(cd.size())), w32(eocd, unsigned(body.size())), w16(eocd, 0);
    return body + cd + eocd;
}

// Sahte sınıf: CAFEBABE + sabit havuzu benzeri length-prefixed UTF-8 dizgeler (gerçek JVM sınıfı değil).
static std::string fake_class(const std::vector<std::string>& strs) {
    std::string s("\xCA\xFE\xBA\xBE\0\0\0\x41", 8);
    for (const std::string& x : strs) s += char(1), s += char((x.size() >> 8) & 0xFF), s += char(x.size() & 0xFF), s += x;
    return s;
}
static const std::string kMeta = R"({"schemaVersion":1,"id":"ornekmod","version":"1.0.0"})";

static Verdict judge(const YaraEngine& y, const std::string& data) {
    ScanOptions opt;
    std::string err;
    return scan_buffer(y, data, opt, err);
}
static bool has_rule(const Verdict& v, const char* r) {
    for (const auto& h : v.hits)
        if (h.second.rule == r) return true;
    return false;
}

int main(int argc, char** argv) {
    YaraEngine y;
    std::string err;
    check(y.init(err), "gomulu kurallar derlenir");
    if (!err.empty()) std::printf("  %s\n", err.c_str());
    check(y.rule_count() >= 15, "en az 15 kural");
    check(embedded_rules().find("rule PPLG_Fractureiser_Markers") != std::string::npos, "kural metni cozulur");
    // v6.4: kurallar hiçbir libyara modülü (pe, elf, math...) içe aktarmaz; modül ayrıştırıcıları taranan veriye dokunmaz.
    check(embedded_rules().find("import \"") == std::string::npos, "kurallar modul ice aktarmaz (pe/elf ayristirici kapali)");

    // 1) Temiz mod
    const std::string clean = make_zip({{"fabric.mod.json", kMeta},
                                        {"a/b/Ornek.class", fake_class({"java/lang/Object", "net/minecraft/class_310", "render"}), true}});
    Verdict v = judge(y, clean);
    check(v.level == "clean" && v.zip == "ok", "temiz jar temiz cikar");

    // 2) Fractureiser izi (deflate girdi)
    v = judge(y, make_zip({{"fabric.mod.json", kMeta}, {"x/Y.class", fake_class({"dev/neko/nekoclient/Client", "run"}), true}}));
    check(v.level == "malware" && has_rule(v, "PPLG_Fractureiser_Markers"), "Fractureiser izi zararli");
    check(!v.hits.empty() && v.hits[0].first == "x/Y.class", "bulgu ic yolu verilir");

    // 3) Discord token hırsızı, iç içe jar içinde
    const std::string inner = make_zip({{"s/T.class", fake_class({"Local Storage", "leveldb", "dQw4w9WgXcQ:", "discord"}), true}});
    v = judge(y, make_zip({{"fabric.mod.json", kMeta}, {"META-INF/jars/lib.jar", inner, true}}));
    check(v.level == "malware" && has_rule(v, "PPLG_Discord_Token_Stealer"), "ic ice jar'daki token hirsizi zararli");
    bool nested = false;
    for (const auto& h : v.hits) nested |= h.first == "META-INF/jars/lib.jar!/s/T.class";
    check(nested, "ic ice yol a.jar!/b.class bicimi");

    // 4) Şüpheli puanı: ProcessBuilder tek başına not, kodlanmış PowerShell ile şüpheli
    v = judge(y, make_zip({{"p/P.class", fake_class({"java/lang/ProcessBuilder", "start"})}}));
    check(v.level == "note" && v.score == 2, "yalniz ProcessBuilder: not (bulgu degil)");
    v = judge(y, make_zip({{"p/P.class", fake_class({"java/lang/ProcessBuilder", "powershell", "-EncodedCommand"})}}));
    check(v.level == "suspicious" && v.score >= 5, "ProcessBuilder + gizli PowerShell: supheli");

    // 5) Arşiv içinde betik ve PE
    std::string pe(512, '\0');
    pe[0] = 'M', pe[1] = 'Z', pe[0x3C] = char(0x80), pe[0x80] = 'P', pe[0x81] = 'E';
    v = judge(y, make_zip({{"run.bat", "@echo off"}, {"natives/x.dll", pe}, {"q/Q.class", fake_class({"java/lang/ProcessBuilder"})}}));
    check(has_rule(v, "PPLG_Script_In_Mod") && has_rule(v, "PPLG_Native_Binary_In_Archive") && v.level == "suspicious",
          "jar icinde .bat + .dll + ProcessBuilder: supheli");
    v = judge(y, pe);
    check(v.level == "clean", "tek basina PE dosyasi YARA'da temiz (genel tarama Defender'in isi)");

    // 6) Zip bombası: büyük bildirilen boyut ve aşırı oran, bellek ayırmadan reddedilir
    v = judge(y, make_zip({{"big.bin", "abc", false, 200u << 20}}));
    check(v.zip == "bomb" && has_rule(v, "PPLG_Zip_Bomb"), "200 MB bildirilen girdi: bomba");
    {
        // stb'nin sıkıştırıcısı zlib kadar sıkı değil; oran sınırı burada 50'ye çekilerek denetlenir.
        const std::string zeros = make_zip({{"zeros.bin", std::string(4u << 20, '\0'), true}});
        ZipLimits lim;
        lim.maxRatio = 50;
        int seen = 0;
        const ZipStatus st = zip_walk(zeros, lim, [&](const std::string&, const std::string&, int) { ++seen; });
        check(st == ZipStatus::Bomb && seen == 0, "4 MB sifir (oran sinirini asar): acilmadan bomba");
        ZipLimits tot;
        tot.maxTotalBytes = 1u << 20;
        check(zip_walk(zeros, tot, [](const std::string&, const std::string&, int) {}) == ZipStatus::Bomb,
              "toplam acilan bayt siniri");
    }
    v = judge(y, std::string("PK\3\4bozuk"));
    check(v.level == "clean" && v.zip != "ok", "bozuk arsiv cokmeden gecilir");

    // 7) İşletim sistemi motoru çıktıları
    const std::string mp =
        "Scan starting...\r\nScan finished.\r\nScanning C:\\Users\\a\\Downloads found 2 threats.\r\n\r\n"
        "----------------------------- Threat information ------------------------------\r\n"
        "Threat                  : Trojan:Win32/Example!ml\r\nResources               : 2 total\r\n"
        "    file                : C:\\Users\\a\\Downloads\\x.exe\r\n"
        "    file                : C:\\Users\\a\\Downloads\\y.zip->z.exe\r\n";
    const auto mh = parse_mpcmdrun(mp);
    check(mh.size() == 2 && mh[0].threat == "Trojan:Win32/Example!ml" && mh[0].path == "C:\\Users\\a\\Downloads\\x.exe",
          "MpCmdRun ciktisi ayristirilir");
    check(mpcmdrun_failure(mp).empty(), "tehdit ciktisi hata sayilmaz");
    const std::string mpFail = "[Failed][0x80004005] Belirtilmemis hata\r\nCmdTool: Failed with hr = 0x80004005. Check C:\\x.log\r\n";
    check(mpcmdrun_failure(mpFail) == "0x80004005" && parse_mpcmdrun(mpFail).empty(),
          "Defender kapali (cikis kodu 2): hata, tehdit degil");
    const auto ch = parse_clamscan("/home/a/mods/x.jar: Java.Malware.Fractureiser-1 FOUND\n/home/a/ok.jar: OK\n");
    check(ch.size() == 1 && ch[0].path == "/home/a/mods/x.jar" && ch[0].threat == "Java.Malware.Fractureiser-1",
          "clamscan ciktisi ayristirilir");

    // 7a) v7.0 macOS: clamscan yolu (Finder PATH'inde Homebrew yok) ve com.apple.quarantine kaynağı.
    {
        auto only = [](const std::string& want) { return [want](const std::string& c) { return c == want; }; };
        check(find_clamscan("/usr/bin:/bin", only("/opt/homebrew/bin/clamscan")) == "/opt/homebrew/bin/clamscan",
              "clamscan: Apple Silicon Homebrew yolu");
        check(find_clamscan("/usr/bin:/bin", only("/usr/local/bin/clamscan")) == "/usr/local/bin/clamscan",
              "clamscan: Intel Homebrew yolu");
        check(find_clamscan("/x/y:/z", only("/z/clamscan")) == "/z/clamscan", "clamscan: once PATH");
        check(find_clamscan("goreli:/a", only("goreli/clamscan")).empty(), "clamscan: goreli PATH parcasi atlanir");
        check(find_clamscan("", only("/yok")).empty(), "clamscan yoksa bos");
        check(quarantine_origin("0083;676f1a2b;Safari;1A2B-3C") == "Safari", "karantina: indiren uygulama");
        check(quarantine_origin("0081;676f1a2b;;") == "bilinmiyor" && quarantine_origin("bozuk") == "bilinmiyor",
              "karantina: bos/bozuk deger");
        check(quarantine_origin(std::string("0083;1;Ki\x1b[2Jm;U")) == "Ki[2Jm", "karantina: denetim karakteri atilir");
        std::string qv;
        check(!quarantine_attr(fs::temp_directory_path(), qv) || is_apple(), "karantina: macOS disinda okunmaz");
    }

    // 7b) v6.4 negatif: dosya adına gömülü satır sonu clamscan çıktısında sahte "FOUND" satırı üretir. Ayrıştırıcı onu
    // görür, ama os_hit_acceptable hedef dışı / olmayan / sembolik bağ yolları reddeder (Karantina/Sil'e ulaşmaz).
    {
        const fs::path t = fs::temp_directory_path() / "pplg_test_hedef";
        std::error_code e;
        fs::remove_all(t, e);
        fs::create_directories(t / "mods");
        std::ofstream(t / "mods" / "a.jar", std::ios::binary) << "x";
        std::ofstream(t / "disarida.txt", std::ios::binary) << "x";
        const std::string tm = to_utf8(t / "mods");
        const auto sp = parse_clamscan(tm + "/kotu\n" + to_utf8(t / "disarida.txt") + ": Fake FOUND\n" + tm + "/a.jar: Real FOUND\n");
        check(sp.size() == 2 && sp[0].path == to_utf8(t / "disarida.txt"), "sahte satir ayristiriciya ulasir (beklenen)");
        const std::vector<fs::path> tg = {t / "mods"};
        check(!os_hit_acceptable(sp[0].path, tg), "hedef disi sahte yol reddedildi");
        check(os_hit_acceptable(sp[1].path, tg), "hedefteki gercek dosya kabul edildi");
        check(!os_hit_acceptable(tm + "/../disarida.txt", tg), "'..' ile kacis reddedildi");
        check(!os_hit_acceptable("/etc/passwd", tg) && !os_hit_acceptable("", tg) && !os_hit_acceptable("mods/a.jar", tg),
              "mutlak olmayan / bos / hedef disi yol reddedildi");
        check(!os_hit_acceptable(tm + "/yok.jar", tg) && !os_hit_acceptable(tm, tg), "olmayan dosya ve klasor reddedildi");
#ifndef _WIN32
        fs::create_symlink(t / "disarida.txt", t / "mods" / "bag.jar", e);
        check(!e && !os_hit_acceptable(tm + "/bag.jar", tg), "sembolik bag reddedildi");
#endif
        fs::remove_all(t, e);
        // Windows komut satırı tırnaklaması (CommandLineToArgvW kuralları): sondaki "\" kapanış tırnağını kaçırmaz.
        check(quote_windows_arg(L"C:\\a b\\") == L"\"C:\\a b\\\\\"", "sondaki ters egik cizgi ikilenir");
        check(quote_windows_arg(L"a\"b") == L"\"a\\\"b\"" && quote_windows_arg(L"x\\\"y") == L"\"x\\\\\\\"y\"",
              "gomulu tirnak kacar");
        check(quote_windows_arg(L"C:\\a\\b") == L"\"C:\\a\\b\"", "ortadaki ters egik cizgi degismez");
    }

    // 8) Klasör taraması ve JSON satırları
    const fs::path dir = fs::temp_directory_path() / "pplg_test_dir";
    fs::remove_all(dir);
    fs::create_directories(dir / "mods");
    std::ofstream(dir / "mods" / "temiz.jar", std::ios::binary) << clean;
    std::ofstream(dir / "mods" / "kotu.jar", std::ios::binary)
        << make_zip({{"x/Y.class", fake_class({"files.skyrage.de"}), true}});
    std::vector<std::string> lines;
    ScanOptions opt;
    opt.targets = {dir};
    opt.osEngine = false;
    const int rc = run_scan(opt, y, [&](const std::string& l) { lines.push_back(l); }, nullptr);
    int findings = 0;
    bool doneOk = false;
    for (const std::string& l : lines) {
        findings += l.find("\"ev\":\"finding\"") != std::string::npos;
        doneOk |= l.find("\"ev\":\"done\"") != std::string::npos && l.find("\"files\":2") != std::string::npos;
    }
    check(rc == kMalware && findings == 1 && doneOk, "klasor taramasi: 2 dosya, 1 zararli, cikis kodu 2");
    fs::remove_all(dir);

    // 9) JSON kaçışı
    check(json_str("a\"b\\\n\xff") == "\"a\\\"b\\\\\\n\\ufffd\"", "JSON kacisi + gecersiz UTF-8");

    // 10) pplg ikilisi kendi kural metnini düz taşımaz: yanındaki pplg taranınca temiz çıkmalı
    if (argc > 1) {
        std::ifstream f(argv[1], std::ios::binary);
        const std::string self((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        v = judge(y, self);
        check(!self.empty() && v.level != "malware" && v.level != "suspicious", "pplg kendisini zararli saymaz");
    }

    std::printf("pplg_test: %s (%d hata)\n", g_fail ? "HATA" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}
