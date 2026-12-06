// platform.h — UTF-8 yollar, dosya okuma/yazma, exe klasörü, süreç başlatma (Windows / Linux).
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace hl {

namespace fs = std::filesystem;

fs::path    P(const std::string& utf8);  // UTF-8 -> yol (Windows'ta geniş karakter)
std::string U(const fs::path& p);        // yol -> UTF-8

bool read_text(const fs::path& p, std::string& out);
bool write_text(const fs::path& p, const std::string& data);  // geçici dosya + yeniden adlandırma

fs::path exe_dir();  // çalışan launcher'ın klasörü
bool     is_windows();

// Linux: PATH'teki çalıştırılabilir dosyanın tam yolu; yoksa "" (Windows'ta her zaman "").
std::string find_in_path(const std::string& name);
// Linux: çağıran thread'in nice değerini ayarlar; posix_spawn ile başlatılan süreç bunu devralır. Eski değer old'a.
// Yetki yoksa (CAP_SYS_NICE ya da limits.conf nice sınırı) false + errno metni err'e. Windows'ta false.
bool set_thread_nice(int value, int& old, std::string& err);

// Ayrık süreç başlatır (launcher kapansa da oyun sürer). stdout/stderr logPath'e eklenir.
// Dönüş: PID (>0) ya da 0; hata metni err'e.
// aboveNormal: Windows'ta ABOVE_NORMAL_PRIORITY_CLASS ile başlatır (Linux'ta yok sayılır).
long spawn_detached(const std::vector<std::string>& argv, const fs::path& cwd, const fs::path& logPath,
                    std::string& err, bool aboveNormal = false);

} // namespace hl
