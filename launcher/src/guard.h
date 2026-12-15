// guard.h — v6.3 PPL Guard (PPLG) launcher tarafı: ayrı pplg sürecini başlatır, satır satır JSON çıktısını okur.
// pplg, oyun motoruyla (engine.dll / libengine.so) hiçbir kod paylaşmaz ve yalnızca kullanıcı "Tara" deyince çalışır.
// Oyun açıkken tarama başlatılamaz; süren tarama oyun başlarken durdurulur (watch_game -> guard_stop).
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <thread>
#include <vector>

#include "platform.h"

namespace hl {

struct GuardRule {
    std::string rule, level, family, tr, en, inner;
    int         score = 0;
};

struct GuardFinding {
    std::string path, sha256, level, threat;  // threat: Defender/ClamAV adı
    std::vector<std::string> engines;         // "yara", "defender", "clamav"
    std::vector<GuardRule>   rules;
    int  score = 0;
    enum State { Open, Quarantined, Deleted } state = Open;
};

struct GuardSummary {
    long long   files = 0, bytes = 0, skipped = 0, notes = 0, errors = 0;
    int         malware = 0, suspicious = 0, rules = 0;
    std::string osEngine, osNote;
    bool        osAvailable = false, osRan = false, cancelled = false, done = false;
    double      seconds = 0;
};

struct GuardReport {
    std::vector<std::string>  targets;
    std::vector<GuardFinding> findings;
    GuardSummary sum;
    std::string  phase = "yara";  // yara | os
    std::string  current;         // şu an taranan dosya
    std::string  err;             // başlatma/çıktı hatası
    int          exitCode = -1;
    // v7.0 macOS: Gatekeeper karantina işaretli (internetten indirilmiş) dosyalar: (yol, indiren uygulama). Bilgi.
    std::vector<std::pair<std::string, std::string>> downloaded;
};

// Tek bir pplg çıktı satırını rapora işler (bulgular yola göre birleşir: YARA + Defender aynı dosyada tek kart).
void guard_apply_line(GuardReport& r, const std::string& line);
// pplg ikilisi: launcher'ın klasöründe pplg.exe / pplg.
fs::path pplg_path();

// v6.4: p, tarama hedeflerinden birinin içinde mi (ya da kendisi mi)? ".." ve sembolik bağlar çözülür; Windows'ta
// büyük/küçük harf duyarsız. guard_apply_line hedef dışı bulguları atar.
bool guard_within_targets(const std::vector<std::string>& targets, const std::string& path);
// v6.4: Karantinaya Al / Sil yalnızca bu true ise yapılır: yol raporun hedeflerinden birinin içinde ve şu an sıradan
// bir dosya (sembolik bağ, klasör ya da aygıt değil). why: reddetme nedeni.
bool guard_path_actionable(const GuardReport& r, const std::string& path, std::string* why = nullptr);

class GuardScan {
public:
    ~GuardScan() { cancel(); }
    // Hedefleri taratır. wake: yeni çıktı geldiğinde çağrılır (glfwPostEmptyEvent). Zaten çalışıyorsa false.
    bool start(const std::vector<fs::path>& targets, bool osEngine, std::function<void()> wake);
    void cancel();  // pplg (ve onun Defender/ClamAV alt süreci) hemen sonlanır
    bool running() const { return st_ && st_->running.load(); }
    bool has_report() const { return st_ != nullptr; }
    GuardReport snapshot() const;
    // Kullanıcı işlemi sonrası kartın durumunu günceller (Karantina/Sil).
    void set_state(const std::string& path, GuardFinding::State s);

private:
    struct State {
        std::atomic<bool> running{false}, stop{false};
        mutable std::mutex m;
        GuardReport rep;
    };
    std::shared_ptr<State> st_;
    std::thread th_;
};

// Güvenlik sekmesinin durumu (App::guard).
struct GuardUi {
    GuardScan scan;
    char      path[1024] = {0};  // elle yazılan ya da sürüklenip bırakılan hedef
    bool      osEngine = true;   // Defender (Windows) / ClamAV (Linux) da kullanılsın
    bool      visible = false;   // bu karede Güvenlik sayfası çizildi (sürükle-bırak hedefi)
    std::string confirmDelete;   // silme onayı bekleyen bulgu yolu
    std::string status;          // son kullanıcı işleminin sonucu
};

// Rapor kartında gösterilen VirusTotal bağlantısı (dosya yüklenmez, yalnızca özet aranır). v6.4: özet 64 haneli
// onaltılık değilse boş döner (düğme gizlenir).
std::string guard_vt_url(const std::string& sha256);

} // namespace hl
