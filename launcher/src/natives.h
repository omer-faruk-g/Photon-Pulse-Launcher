// natives.h — v7.2: 1.19 öncesi Minecraft sürümlerinin yerel kütüphanelerini (LWJGL 2/3, jinput, OpenAL...) sınıflandırıcı
// jar'larından versions/<profil>/natives klasörüne açar. Resmi launcher'ın yaptığı gibi META-INF ve "extract.exclude"
// girdileri atlanır. 1.19 ve sonrası yerel kütüphaneleri kendisi çıkarır (natives-* sınıf yolu jar'ları), dokunulmaz.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

// mc: Mojang sürüm kimliği (versions/<mc>/<mc>.json okunur). profileId: oyunun açıldığı profil (natives yeri).
// Açılacak bir şey yoksa ya da dosyalar zaten aynıysa hiçbir şey yazmadan true döner. extracted: yazılan dosya sayısı.
bool natives_extract(const fs::path& mcDir, const std::string& mc, const std::string& profileId, int& extracted,
                     std::string& err);

// Arşivdeki bir girdi açılmalı mı (dizin, META-INF/, exclude önekleri ve güvensiz yollar hariç).
bool natives_entry_wanted(const std::string& name, const std::vector<std::string>& exclude);

} // namespace hl
