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
fs::path exe_path();  // v5.0: çalışan launcher'ın tam yolu (--gfx-probe alt süreci için)
bool     is_windows();

// Linux: PATH'teki çalıştırılabilir dosyanın tam yolu; yoksa "" (Windows'ta her zaman "").
std::string find_in_path(const std::string& name);
// Linux: çağıran thread'in nice değerini ayarlar; posix_spawn ile başlatılan süreç bunu devralır. Eski değer old'a.
// Yetki yoksa (CAP_SYS_NICE ya da limits.conf nice sınırı) false + errno metni err'e. Windows'ta false.
bool set_thread_nice(int value, int& old, std::string& err);

// v3.3: oyun sürecinin tutamağı (Windows: HANDLE, Linux: pid). 0 = yok.
using ProcHandle = long long;

// Ayrık süreç başlatır (launcher kapansa da oyun sürer). stdout/stderr logPath'e eklenir.
// Dönüş: PID (>0) ya da 0; hata metni err'e.
// aboveNormal: Windows'ta ABOVE_NORMAL_PRIORITY_CLASS ile başlatır (Linux'ta yok sayılır).
// handleOut verilirse süreç tutamağı açık bırakılır (wait_process ile beklenir ve kapatılır).
long spawn_detached(const std::vector<std::string>& argv, const fs::path& cwd, const fs::path& logPath,
                    std::string& err, bool aboveNormal = false, ProcHandle* handleOut = nullptr);

// Süreç bitene kadar bloklar (WaitForSingleObject / waitpid: bekleyen thread CPU kullanmaz) ve tutamağı kapatır.
// Çıkış kodu exitCode'a (Linux'ta sinyalle biten süreç 128 + sinyal). Beklenemezse false.
bool wait_process(ProcHandle h, int& exitCode);
// v5.0: en çok timeoutMs bekler; süre dolarsa süreci öldürür ve false döner (tutamak her durumda kapanır).
bool wait_process_for(ProcHandle h, int timeoutMs, int& exitCode);
// v5.1: fiziksel bellek (MB); okunamazsa 0.
long long total_ram_mb();

} // namespace hl
