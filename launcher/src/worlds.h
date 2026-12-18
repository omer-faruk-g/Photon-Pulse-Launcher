// worlds.h — v7.4 Dünya (save) yöneticisi ve ekran görüntüsü galerisi (diskteki dosyalar; ağ yok, oyuna girmez).
//   Dünyalar: <oyun>/saves/<klasör>/level.dat (gzip + NBT) okunur: ad, son oynama, oyun modu, sürüm, hardcore, boyut.
//   Yedek:    <mcDir>/photonpulse/backups/<kategori>-<dünya>-<tarih>.zip (sıkıştırmasız zip; bölge dosyaları zaten sıkışık)
//   Sil:      kalıcı silme yok: dünya <oyun>/.ppl_trash/<dünya>-<zaman>/ klasörüne taşınır (geri alınabilir)
//   Geri yükle: yedek zip'i yeni bir klasöre açılır (var olan dünyanın üzerine yazılmaz).
//   Galeri:   <oyun>/screenshots/*.png (en yeniden eskiye).
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct WorldInfo {
    std::string folder, name, version;
    long long   lastPlayed = 0;  // Unix ms
    int         gameType = 0;    // 0 survival, 1 creative, 2 adventure, 3 spectator
    bool        hardcore = false;
    long long   bytes = 0;
    fs::path    dir;
};

// gzip'li level.dat baytlarından alanlar (Data bileşeni). Bozuksa false.
bool level_dat_parse(const std::string& gz, WorldInfo& out);
std::vector<WorldInfo> worlds_list(const fs::path& gameDir, bool withSize = true);  // son oynanan en üstte
bool world_backup(const WorldInfo& w, const fs::path& outDir, const std::string& prefix, fs::path& out, std::string& err);
bool world_trash(const fs::path& gameDir, const WorldInfo& w, fs::path& moved, std::string& err);
// Yedek zip'ini <saves>/<ad> (çakışırsa " (2)") klasörüne açar. Zip'te tek kök klasör ve level.dat olmalı.
bool world_restore(const fs::path& zip, const fs::path& savesDir, std::string& folder, std::string& err);
std::vector<fs::path> world_backups(const fs::path& backupDir);
bool world_copy(const WorldInfo& w, const fs::path& toSaves, std::string& folder, std::string& err);  // başka kategoriye

struct Shot {
    fs::path    path;
    long long   mtime = 0;  // saniye
    long long   bytes = 0;
};
std::vector<Shot> screenshots_list(const std::vector<fs::path>& gameDirs);  // en yeni önce

} // namespace hl
