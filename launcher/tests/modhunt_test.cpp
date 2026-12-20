// modhunt_test.cpp — v7.7 Mod Avcısı: ikiye bölme mantığı (her olası suçlu için benzetim), bağımlılık zinciri,
// "sorun modlarda değil" ve tutarsız sonuç, JSON gidiş-dönüş ve gerçek klasörde taşıma / geri koyma.
#include <cstdio>
#include <fstream>
#include <string>

#include "modhunt.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what.c_str());
    if (!ok) ++g_fail;
}

static std::vector<HuntMod> sample(int n) {
    std::vector<HuntMod> v;
    for (int i = 0; i < n; ++i) {
        char jar[32], id[32];
        std::snprintf(jar, sizeof(jar), "mod%02d.jar", i);
        std::snprintf(id, sizeof(id), "mod%02d", i);
        v.push_back({jar, {id}, {}});
    }
    return v;
}

// Oyun "çöker" = suçlu açık ve suçlunun bağımlılıkları da açık (yoksa Fabric eksik mod der: avcı bunu zaten önler).
static int run_hunt(std::vector<HuntMod> mods, const std::string& culprit, ModHunt& out) {
    ModHunt h = hunt_begin("/tmp/x", std::move(mods));
    int rounds = 0;
    while (h.active && !h.done && rounds < 64) {
        // Plan tutarlılığı: açık her jar'ın avdaki bağımlılıkları da açık olmalı.
        for (const HuntMod& m : h.mods)
            if (hunt_enabled(h, m.jar))
                for (const std::string& need : m.needs)
                    for (const HuntMod& p : h.mods)
                        for (const std::string& pr : p.provides)
                            if (pr == need && !hunt_enabled(h, p.jar)) check(false, "bagimlilik kapali kaldi: " + m.jar);
        const bool crashed = !culprit.empty() && hunt_enabled(h, culprit);
        hunt_result(h, crashed);
        ++rounds;
    }
    out = h;
    return rounds;
}

int main() {
    // 1) Her olası suçlu için doğru jar bulunur ve tur sayısı sınırı aşılmaz.
    for (int n : {1, 2, 3, 7, 16, 40, 100}) {
        bool all = true;
        int worst = 0;
        for (int c = 0; c < n; ++c) {
            ModHunt h;
            char jar[32];
            std::snprintf(jar, sizeof(jar), "mod%02d.jar", c);
            const int r = run_hunt(sample(n), jar, h);
            worst = std::max(worst, r);
            all &= h.done && h.outcome == "found" && h.culprit == jar;
        }
        check(all && worst <= hunt_max_rounds(n),
              std::to_string(n) + " mod: her suclu bulunur, en cok " + std::to_string(worst) + " tur (sinir " +
                  std::to_string(hunt_max_rounds(n)) + ")");
    }
    check(hunt_max_rounds(40) == 7, "40 mod en cok 7 tur");

    // 2) Bağımlılık: kütüphaneye muhtaç modlar kütüphaneyle birlikte kapanır; suçlu kütüphane de olsa bulunur.
    {
        std::vector<HuntMod> m = sample(10);
        m.push_back({"cloth-config.jar", {"cloth-config"}, {}});
        m.push_back({"owo-lib.jar", {"owo"}, {}});
        for (int i = 0; i < 6; ++i) m[i].needs = {"cloth-config"};
        m[7].needs = {"owo", "minecraft", "fabric-api"};  // avda olmayan bağımlılıklar yok sayılır
        bool all = true;
        for (const char* culprit : {"cloth-config.jar", "mod03.jar", "mod07.jar", "owo-lib.jar", "mod09.jar"}) {
            ModHunt h;
            run_hunt(m, culprit, h);
            all &= h.outcome == "found" && h.culprit == culprit;
            if (!(h.outcome == "found" && h.culprit == culprit)) std::printf("  suclu %s -> %s %s\n", culprit, h.outcome.c_str(), h.culprit.c_str());
        }
        check(all, "bagimliliklar: kutuphane ve ona muhtac modlar birlikte, suclu yine bulunur");
    }

    // 3) Hiç mod yokken de çöküyorsa: suçlu kullanıcı modları değil (ilk turda biter).
    {
        ModHunt h = hunt_begin("/tmp/x", sample(8));
        check(h.active && h.round == 0 && h.enabled.empty(), "tur 0: tum modlar kapali");
        hunt_result(h, true);
        check(h.done && h.outcome == "not_mods" && h.enabled.size() == 8, "hic mod yokken de cokuyor -> 'modlarda degil', hepsi geri acilir");
    }
    // 4) Tutarsız sonuç (çökme bazen oluyor): şüpheli kalmaz -> flaky.
    {
        ModHunt h = hunt_begin("/tmp/x", sample(4));
        hunt_result(h, false);  // modsuz çökmedi
        hunt_result(h, false);  // yarı açık: çökmedi -> kapalı yarıda
        hunt_result(h, false);  // diğer yarı açık: yine çökmedi -> şüpheli kalmadı
        check(h.done && (h.outcome == "flaky" || h.outcome == "found"), "tutarsiz sonuc: av biter (" + h.outcome + ")");
    }
    // 5) Hepsi birbirine bağlı (döngü): bölünemez -> tangled.
    {
        std::vector<HuntMod> m = {{"a.jar", {"a"}, {"b"}}, {"b.jar", {"b"}, {"a"}}};
        ModHunt h = hunt_begin("/tmp/x", m);
        hunt_result(h, false);
        check(h.done && h.outcome == "tangled", "dongulu bagimlilik: av 'birbirine bagli' ile biter");
    }
    // 6) Güvensiz jar adı ava girmez.
    {
        ModHunt h = hunt_begin("/tmp/x", {{"../evil.jar", {"e"}, {}}, {"ok.jar", {"o"}, {}}});
        check(h.mods.size() == 1 && h.mods[0].jar == "ok.jar", "guvensiz dosya adi atlanir");
    }
    // 7) JSON gidiş-dönüş; bozuk dosya reddedilir.
    {
        std::vector<HuntMod> m = sample(9);
        m[2].needs = {"mod05"};
        ModHunt h = hunt_begin("C:/Users/Ömer/mods", m), back;
        hunt_result(h, false);
        check(hunt_from_json(hunt_to_json(h), back) && back.active && back.round == h.round && back.suspects == h.suspects &&
                  back.enabled == h.enabled && back.testing == h.testing && back.mods.size() == 9 &&
                  back.mods[2].needs == std::vector<std::string>{"mod05"} && back.userDir == h.userDir,
              "json gidis-donus");
        ModHunt x;
        check(!hunt_from_json("{\"active\": true, \"userDir\": \"/t\", \"mods\": [{\"jar\": \"../../a.jar\"}]}", x) &&
                  !hunt_from_json("bozuk", x),
              "bozuk / yol disina cikan json reddedilir");
    }
    // 8) Gerçek klasör: taşı, geri koy.
    {
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() / "ppl_modhunt_test";
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        std::vector<HuntMod> m = sample(6);
        for (const HuntMod& x : m) std::ofstream(dir / x.jar) << x.jar;
        ModHunt h = hunt_begin(U(dir), m);
        std::string err;
        bool ok = hunt_apply(h, err);
        int inDir = 0, inHunt = 0;
        for (const HuntMod& x : m) inDir += fs::exists(dir / x.jar), inHunt += fs::exists(hunt_dir(dir) / x.jar);
        check(ok && inDir == 0 && inHunt == 6, "tur 0: tum jar'lar av klasorune tasinir");
        hunt_result(h, false);
        ok = hunt_apply(h, err);
        inDir = 0;
        for (const HuntMod& x : m) inDir += fs::exists(dir / x.jar) == hunt_enabled(h, x.jar);
        check(ok && inDir == 6, "tur 1: acik olanlar klasorde, kapalilar av klasorunde");
        ok = hunt_restore_all(dir, err);
        inDir = 0;
        for (const HuntMod& x : m) inDir += fs::exists(dir / x.jar);
        check(ok && inDir == 6 && !fs::exists(hunt_dir(dir)), "durdur: hepsi geri konur, av klasoru silinir");
        fs::remove_all(dir, ec);
    }

    std::printf("%s (%d hata)\n", g_fail ? "modhunt: HATA" : "modhunt: tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}
