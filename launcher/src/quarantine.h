// quarantine.h — v6.3 PPL Guard karantinası: <veri klasörü>/quarantine/. Dosya, adı rastgele kimlik olan ve tüm
// baytları XOR'lanmış bir kopyaya dönüştürülür (yanlışlıkla çalıştırılamaz, antivirüsler tekrar tetiklenmez), sonra
// asıl dosya silinir. index.json asıl yolu ve tehdidi tutar. Geri Yükle aynı baytları asıl yerine yazar.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct QEntry {
    std::string id, orig, sha256, threat, level;
    long long   size = 0, at = 0;  // at: unix saniye
};

fs::path quarantine_dir();  // data_dir()/quarantine (yoksa oluşturulur)

// Taşır. Başarılıysa kimlik id'ye. 1 GB üstü dosyalar reddedilir.
bool quarantine_add(const fs::path& src, const std::string& sha256, const std::string& threat, const std::string& level,
                    std::string& id, std::string& err, const fs::path& dir = quarantine_dir());
// Asıl yerine geri yazar (orada aynı adlı dosya varsa reddeder) ve karantinadan çıkarır.
bool quarantine_restore(const std::string& id, std::string& err, const fs::path& dir = quarantine_dir());
// Karantinadaki kopyayı kalıcı olarak siler.
bool quarantine_remove(const std::string& id, std::string& err, const fs::path& dir = quarantine_dir());
std::vector<QEntry> quarantine_list(const fs::path& dir = quarantine_dir());

} // namespace hl
