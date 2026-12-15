// updater.h — v6.5 otomatik güncelleme (Windows / Linux).
//
// Proje kuralı: derlenmiş dosya (exe/jar) GitHub deposuna da Releases'a da konmaz. Tek ikili kaynağı, sitedeki
// "Canlı derleme" düğmesinin kullandığı yol: .github/workflows/on-demand-build.yml (1 günlük artifact) ve onu başlatan
// Cloudflare köprüsü (bridge/worker.js). Güncelleyici aynı yolu kullanır:
//   1. raw.githubusercontent.com: main dalındaki launch.h -> kLauncherVersion. Kurulu sürümden yeni değilse biter
//      (tek küçük istek, API kotası harcanmaz).
//   2. Köprü GET /latest?platform= -> son başarılı derleme (run id). Yoksa ya da eskiyse POST /build ile derleme
//      başlatılır (köprü 23 saat içindeki aynı derlemeyi yeniden kullanır, IP başına saatte 2, en çok 3 eşzamanlı).
//      Derleme sürerken GET /build/<id> ile beklenir (20-40 dk).
//   3. Doğrulama köprüden BAĞIMSIZ olarak doğrudan api.github.com'dan yapılır: run bu deponun on-demand-build.yml'i
//      mi, main dalında mı, başarılı mı; Package işinin SHA256 notlarından dosya parmak izleri; run'ın commit'indeki
//      launch.h'ten sürüm. Köprü yalnızca indirme adresini verir; zip içindeki her dosya bu parmak izleriyle
//      karşılaştırılır, tutmayan güncelleme atılır.
//   4. Doğrulanan dosyalar <veri klasörü>/update/staged/ altına konur. Launcher bir sonraki açılışta (ya da
//      "Yeniden başlat" ile) pencere açılmadan önce dosyaları değiştirir ve yeni sürümü başlatır:
//      HybridLauncher(.exe) ve pplg(.exe) exe klasöründe, hybridengine-<sürüm>.jar <mcDir>/photonpulse/engine/ içinde.
//      Windows'ta çalışan exe yeniden adlandırılır (.old, sonraki açılışta silinir); Linux'ta atomik rename.
// Oyun açıkken indirme ve derleme isteği yapılmaz (ping/bant genişliği). launcher.json "autoUpdate": false kapatır.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net.h"
#include "platform.h"

namespace hl {

struct Json;
struct Config;

// ---- Saf yardımcılar (testli) ----
int         upd_compare(const std::string& a, const std::string& b);  // "v6.4.0" ile "6.10" karşılaştırması: -1/0/1
std::string upd_parse_version(const std::string& launchH);             // launch.h metninden kLauncherVersion ("6.4.0")
std::string upd_platform();  // "windows" | "linux" | "macos" (v7.0: yalnızca bildirim) | "" (desteklenmiyor)
// v7.0: bu platformda launcher kendini değiştirmez, yalnızca yeni sürümü bildirir (macOS .app paketi imzalı).
bool upd_notify_only(const std::string& platform);
constexpr const char* kUpdDownloadPage = "https://omer-faruk-g.github.io/Photon-Pulse-Launcher/build.html?platform=macos";
// on-demand-build run'ı güncelleme için uygun mu (depo, iş akışı, main dalı, workflow_dispatch, başarılı, başlık).
bool upd_check_run(const Json& run, const std::string& repo, const std::string& platform, std::string& err);
// check-runs annotations yanıtından {dosya: sha256}.
std::map<std::string, std::string> upd_parse_sums(const std::string& annotationsJson);
// Platformun gerektirdiği dosyalar (launcher, pplg, tek hybridengine jar'ı) parmak izlerinde var mı.
bool upd_required_files(const std::string& platform, const std::map<std::string, std::string>& sums,
                        std::vector<std::string>& names, std::string& err);

// ---- Zip okuyucu (stored + deflate, Zip64 dahil; dosya başına en çok 512 MB) ----
bool upd_zip_extract(const fs::path& zip, const std::map<std::string, std::string>& wantSha256, const fs::path& outDir,
                     std::string& err);

// ---- Hazırlanan güncelleme ----
struct StagedUpdate {
    std::string version, platform, runId;
    std::map<std::string, std::string> files;  // ad -> sha256
    fs::path dir;
};
fs::path update_root();  // <veri klasörü>/update
bool upd_write_stage(const fs::path& dir, const StagedUpdate& s, std::string& err);
bool upd_read_stage(const fs::path& dir, StagedUpdate& s, std::string& err);  // parmak izleri yeniden doğrulanır

// Dosyaları değiştirir. launcherName: çalışan exe'nin adı (yeniden adlandırılmış olabilir). engineDir boşsa jar atlanır.
// Bir dosya yazılamazsa önceki dosyalar geri alınır.
bool upd_apply(const StagedUpdate& s, const fs::path& exeDir, const std::string& launcherName, const fs::path& engineDir,
               std::string& log, std::string& err);
void upd_cleanup_old(const fs::path& exeDir);  // önceki güncellemeden kalan *.old dosyaları

// main(): pencere açılmadan önce. Hazır güncelleme varsa kurar ve yeni sürümü başlatır: true dönerse çık.
// relaunch false: yalnızca kurar (--update-apply testi).
bool upd_apply_at_start(int argc, char** argv, bool relaunch = true);
// --update-check: tek denetim + indirme + doğrulama, sonucu yazar. Çıkış: 0 güncel/hazır, 1 hata.
int upd_cli_check();

// ---- Ağ uçları (testlerde PPL_UPDATE_BRIDGE / PPL_UPDATE_API / PPL_UPDATE_RAW ile yerel sahte sunucu) ----
struct UpdEndpoints {
    std::string bridge = "https://ppl-build.ppl-build-bridge.workers.dev";
    std::string api = "https://api.github.com";
    std::string raw = "https://raw.githubusercontent.com";
    std::string repo = "omer-faruk-g/Photon-Pulse-Launcher";
    std::string origin = "https://omer-faruk-g.github.io";  // köprünün izin verdiği site kökeni
    static UpdEndpoints from_env();
};

struct UpdNet {
    std::function<HttpResult(const std::string& url, const std::vector<std::string>& headers)> get;
    std::function<HttpResult(const std::string& url, const std::string& body, const std::vector<std::string>& headers)> post;
    std::function<bool(const std::string& url, const fs::path& dst, std::string& err, const std::atomic<bool>* cancel)> download;
    static UpdNet real();
};

enum class UpdState { Idle, Checking, Latest, Building, Downloading, Ready, Failed, Available };

struct UpdStatus {
    UpdState    state = UpdState::Idle;
    std::string msg;            // kullanıcıya gösterilen son durum
    std::string version;        // bulunan / hazırlanan sürüm
    int         percent = -1;   // derleme ya da indirme ilerlemesi
    long long   checkedAt = 0;  // son denetim (epoch sn)
};

struct UpdHooks {
    std::function<void(const UpdStatus&)> report;  // ara durum
    std::function<bool()> gameRunning;              // true iken indirme/derleme isteği beklenir
    const std::atomic<bool>* cancel = nullptr;
    int pollSeconds = 30;                           // derleme ilerlemesi sorgu aralığı
    int buildTimeoutMin = 100;
};

// Tek bir denetim + (gerekirse) derleme bekleme + indirme + doğrulama + hazırlama. Bloklar.
UpdStatus upd_run_once(const UpdNet& net, const UpdEndpoints& ep, const std::string& platform, const std::string& current,
                       const fs::path& root, const UpdHooks& hooks);

// Arka plan güncelleyicisi: açılıştan kısa süre sonra ve 6 saatte bir (autoUpdate açıksa) ya da elle denetler.
class Updater {
public:
    ~Updater() { stop(); }
    void start(bool autoMode, std::function<bool()> gameRunning, std::function<void()> wake);
    void load_state();  // hazır güncelleme / son hata (thread başlatmadan; start bunu da yapar)
    void set_auto(bool on);
    void check_now();
    void stop();
    UpdStatus status() const;
    bool staged(std::string& version) const;  // hazır (doğrulanmış) güncelleme var mı

private:
    void loop();
    void load_locked();
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::thread th_;
    std::atomic<bool> stop_{false};
    bool auto_ = true, now_ = false;
    UpdStatus st_;
    std::function<bool()> gameRunning_;
    std::function<void()> wake_;
};

// "Yeniden başlat ve güncelle": yeni süreç hazırlanan güncellemeyi kurar. true: bu süreç kapanmalı.
bool upd_restart(std::string& err);

} // namespace hl
