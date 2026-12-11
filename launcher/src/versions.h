// versions.h — 1.21.7 sonrası Minecraft sürümleri: Mojang sürüm listesi, Fabric/Quilt profili, kütüphaneler,
// ses/doku dosyaları ve gereken Java çalışma ortamının indirilmesi. Yalnızca launcher'da, OYNA öncesi bir Job içinde.
#pragma once
#include <string>
#include <vector>

#include "job.h"
#include "platform.h"

namespace hl {

constexpr const char* kHomeMc = "1.21.7";  // HybridEngine'in derlendiği sürüm (kurulum profili, ör. TLauncher "sj")

struct McVersion {
    std::string id, url, sha1;
};

// "1.21.10" > "1.21.7", "26.1" > "1.21.10". Sayısal olmayan parçalar 0 sayılır.
int  version_cmp(const std::string& a, const std::string& b);
// Yalnızca kararlı (release) sürümler, kHomeMc'den yeni olanlar, en yeniden eskiye.
bool versions_fetch(std::vector<McVersion>& out, std::string& err);

// Launcher'ın kurduğu profilin kimliği ve klasör adı: "ppl-fabric-1.21.10" (yükleyici sürümünden bağımsız, sabit).
std::string profile_id(const std::string& loader, const std::string& mc);

// Sürümü kurar ya da eksiklerini tamamlar (var olan dosyalar boyutla atlanır). job.cancel ile durdurulabilir.
// loader: "fabric" | "quilt".
bool version_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, Job& job, std::string& err);

// Sürüm JSON'undaki javaVersion.component için Mojang Java çalışma ortamı yolu (javaw/java); yoksa "".
std::string runtime_java(const fs::path& mcDir, const std::string& component);

} // namespace hl
