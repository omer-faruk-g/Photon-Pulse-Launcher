// platform.h — UTF-8 yollar, dosya okuma/yazma, exe klasörü, süreç başlatma (Windows / Linux / macOS).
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
// v7.0: işletim sistemi ve işlemci mimarisi (macOS Universal paket: arm64 + x86_64 dilimleri).
enum class HostOs { Windows, Linux, MacOS };
HostOs      host_os();
bool        is_macos();
// Makinenin gerçek mimarisi: "x86_64" | "arm64" | "other". macOS'ta Rosetta altında çalışan x86_64 dilimi de
// "arm64" döner (Apple Silicon'da her zaman arm64 Java seçilsin diye).
std::string host_arch();
bool        running_under_rosetta();  // yalnızca macOS: x86_64 dilimi Apple Silicon'da çevriliyor mu
// Saf karar (test için): sysctl.proc_translated değeri ve derlenen dilim -> gerçek mimari.
std::string host_arch_for(bool builtArm64, bool builtX64, int procTranslated);

// v6.1: launcher'ın ürettiği dosyalar (günlükler, gfx-probe.json, game_output.log, tanı çıktıları) exe'nin yanına
// (ör. Masaüstü) değil bu klasöre yazılır. launcher.json ve kullanıcı ayarları yerinde kalır.
//   PPL_DATA_DIR ortam değişkeni > exe yanında portable.txt varsa <exe>/ppl-veri >
//   Windows: %LOCALAPPDATA%\PhotonPulse\Launcher, Linux: $XDG_STATE_HOME (ya da ~/.local/state)/photonpulse-launcher,
//   macOS: ~/Library/Application Support/PhotonPulse/Launcher (v7.0).
// Klasör oluşturulamazsa exe klasörü kullanılır. İlk çağrıda oluşturulur ve önbelleğe alınır.
fs::path data_dir();
fs::path data_file(const char* name);  // data_dir() / name
// Saf karar fonksiyonu (test için): env(ad) ortam değişkenini ya da "" döndürür.
fs::path data_dir_for(const fs::path& exeDir, bool windows, std::string (*env)(const char*));
fs::path data_dir_for(const fs::path& exeDir, HostOs os, std::string (*env)(const char*));
// v7.0: Minecraft kökü. Windows %APPDATA%\.minecraft, Linux ~/.minecraft,
// macOS ~/Library/Application Support/minecraft (resmi launcher ile aynı). PPL dosyaları <kök>/photonpulse altında.
fs::path default_mc_dir_for(HostOs os, std::string (*env)(const char*));
// v7.0: launcher.json'ın yeri. Windows/Linux: exe yanında (eski davranış). macOS: .app paketi imzalı ve salt
// okunur olabilir (App Translocation), bu yüzden data_dir() altında.
fs::path config_dir_for(HostOs os, const fs::path& exeDir, const fs::path& dataDir);
// Eski sürümlerin exe yanına bıraktığı üretilmiş dosyaları data_dir()'e taşır; taşınan dosya sayısı.
int migrate_generated_files();
extern const char* const kGeneratedFiles[];  // taşınan dosya adları (nullptr ile biter)

// Linux/macOS: PATH'teki çalıştırılabilir dosyanın tam yolu; yoksa "" (Windows'ta her zaman "").
std::string find_in_path(const std::string& name);
// v7.0: varsayılan tarayıcıda / Finder'da açma komutu: macOS "/usr/bin/open", Linux PATH'teki xdg-open; yoksa "".
std::string opener_command();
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
// v6.3: süreç bittiyse true döner, çıkış kodunu yazar ve tutamağı kapatır; sürüyorsa false (beklemez).
bool poll_process(ProcHandle h, int& exitCode);
// v6.3: süreci zorla sonlandırır ve tutamağı kapatır (PPL Guard taramasını durdurmak için).
void kill_process(ProcHandle h);
// v6.3: kullanıcının İndirilenler klasörü (Windows: Known Folder, Linux: XDG_DOWNLOAD_DIR ya da ~/Downloads).
fs::path downloads_dir();
// v5.1: fiziksel bellek (MB); okunamazsa 0.
long long total_ram_mb();

} // namespace hl
