// modpack.h — kilitli modpack: <gameDir>/hybridengine/modpack/manifest.json (tools/install.ps1 yazar) doğrulama/onarım.
// Mod tarafındaki pack/ModpackLock.java ile aynı biçim ve kurallar; asıl garanti burada (oyun başlamadan önce).
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct PackStatus {
    bool                     hasManifest = false;
    int                      total = 0, ok = 0, missing = 0, changed = 0, extra = 0;
    std::vector<std::string> bad;  // "eksik: mods/x.jar", "degismis: config/y.json", "fazla: mods/z.jar"
    std::string              err;
    bool clean() const { return hasManifest && err.empty() && missing == 0 && changed == 0 && extra == 0; }
};

PackStatus modpack_verify(const fs::path& gameDir);
// Eksik/değişmiş dosyaları paketten geri yazar, manifest dışı jar'ları mods/.hybrid_disabled/ altına taşır
// (silmez). Sonra yeniden doğrular; temiz değilse false + err.
bool modpack_repair(const fs::path& gameDir, PackStatus& st, std::string& err);
std::string modpack_summary(const PackStatus& st);  // "kilitli 34/34" | "eksik 1, değişmiş 2, fazla 0"

} // namespace hl
