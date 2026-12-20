// modhunt.h — v7.7 Mod Avcısı: oyunu çökerten (ya da bozan) modu kendi kendine bulur.
//
// Çökme doktoru bir imza bulamazsa ya da sorunlu mod kullanıcının klasöründe değilse kullanıcı avı başlatır. Launcher
// kullanıcının mod klasöründeki jar'ları ikiye böler: bir yarısını geçici olarak <mod klasörü>/.ppl_mod_hunt/ altına
// taşır ve oyunu kendisi yeniden açar. Oyun yine çökerse suçlu açık kalan yarıdadır, çökmezse kapatılan yarıda.
// Her tur şüpheli sayısını yarıya indirir: 40 mod en çok 7 turda (ilk tur "hiç mod yokken de çöküyor mu?") biter.
// Bağımlılıklar korunur: kapatılan bir kütüphaneye muhtaç modlar da aynı turda kapatılır (sahte "eksik mod" çökmesi
// olmasın diye), kütüphaneler önce açık tarafa konur. Av durdurulunca ya da bitince her jar geri yerine taşınır.
// Saf mantık (hunt_*) dosyaya dokunmaz ve modhunt_test ile sınanır; taşıma işlemleri hunt_apply/hunt_restore_all'da.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct HuntMod {
    std::string jar;                    // dosya adı (mod klasöründe)
    std::vector<std::string> provides;  // sağladığı mod kimlikleri
    std::vector<std::string> needs;     // zorunlu bağımlılıkları (kimlik)
};

struct ModHunt {
    bool active = false;
    bool done = false;
    std::string userDir;                 // UTF-8 yol (avın yapıldığı mod klasörü)
    std::vector<HuntMod> mods;           // avın başındaki tüm jar'lar
    std::vector<std::string> suspects;   // hâlâ şüpheli jar'lar
    std::vector<std::string> testing;    // bu turda AÇIK olan şüpheliler
    std::vector<std::string> enabled;    // bu turda açık olan tüm jar'lar (şüpheli + temize çıkmış)
    int round = 0;                       // 0 = tüm modlar kapalı (sorun modlarda mı?)
    std::string culprit;                 // bulunan jar ("" = yok)
    std::string outcome;                 // found | not_mods | flaky | tangled (done olunca)
};

// Avın kaç turda biteceğinin üst sınırı (ilk tur dahil).
int hunt_max_rounds(std::size_t jars);

// Yeni av: tüm jar'lar şüpheli, tur 0 (hepsi kapalı) planlanır. mods boşsa active = false.
ModHunt hunt_begin(const std::string& userDir, std::vector<HuntMod> mods);

// Bu turun sonucu: crashed = sorun yine oldu mu. Sonraki tur planlanır ya da av biter (done).
void hunt_result(ModHunt& h, bool crashed);

// Bir jar bu turda açık mı?
bool hunt_enabled(const ModHunt& h, const std::string& jar);

// Dosyalar: <userDir>/.ppl_mod_hunt
fs::path hunt_dir(const fs::path& userDir);
// Diskteki durumu plana uydurur: kapalı jar'lar av klasörüne, açıklar mod klasörüne taşınır.
bool hunt_apply(const ModHunt& h, std::string& err);
// Av klasöründeki her jar'ı mod klasörüne geri taşır (av bitince, durdurulunca, launcher açılışında yarım kalmışsa).
bool hunt_restore_all(const fs::path& userDir, std::string& err);

std::string hunt_to_json(const ModHunt& h);
bool hunt_from_json(const std::string& text, ModHunt& h);

} // namespace hl
