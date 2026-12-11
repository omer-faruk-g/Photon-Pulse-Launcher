// main.cpp — Photon Pulse Launcher (PPL): GLFW + Dear ImGui (OpenGL 3.3). Sol menü: Oyna, Skin, Performans, Ayarlar.
// Ayarlar exe yanındaki launcher.json'da (mod kurulumda yazar). Skin: <gameDir>/hybridengine/skin.png + skin_model.txt.
// Performans: <gameDir>/hybridengine/render.properties (6.4) + kilitli modpack (oyun başlamadan doğrulanır/onarılır).
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h"
#include "bgwatch.h"
#include "launch.h"
#include "modpack.h"
#include "modscan.h"
#include "net.h"
#include "props.h"
#include "skin.h"
#include "ui.h"
#include "viaproto.h"
#include "stb_image_write.h"

using namespace hl;
using namespace hl::ui;

namespace {

// Mod taraması arka planda: iş parçacığı yalnızca kendi kopyasıyla çalışır, sonucu buraya bırakır.
struct ScanSlot {
    std::mutex    m;
    bool          done = false;
    ModScanResult result;
};

struct App {
    Config cfg;
    SkinEditor skin;
    std::vector<std::string> log;
    char name[32] = {0};
    char java[1024] = {0};
    char mcDir[1024] = {0};
    char gameDir[1024] = {0};
    char version[128] = {0};
    long lastPid = 0;
    PackStatus pack;
    Props render;  // render.properties
    Props eng;     // hybridengine.properties (mod HybridEngineClient okur; satırlar ve yorumlar korunur)
    bool viaLoaded = false, viaInstalled = false;  // ViaFabricPlus (sunucu protokolü); OYNA sonrası yeniden okunur
    std::string viaCur;

    // ---- Mod tarayıcısı / VirusTotal köprüsü (v3.2) ----
    std::shared_ptr<ScanSlot> scan;           // çalışan tarama (yoksa null)
    bool playAfterScan = false;               // OYNA tarama bitince devam eder
    bool vtSkipSession = false;               // "Şimdi Değil": yalnızca bu oturum
    std::vector<ModJar> vtAsk;                // soru penceresindeki jar'lar
    bool vtAskOpen = false;
    std::vector<ModJar> held;                 // mods/.hybrid_hold/ — kullanıcı kararı bekleniyor
    std::set<std::string> knownSha512;        // bu oturumda Modrinth'te bulunanlar
    std::map<std::string, std::pair<std::string, std::string>> hashCache;
    bool scanFresh = false;                   // son tarama sonrası mods/ değişmediyse OYNA yeniden taramaz

    std::set<std::string> approved() const { return {cfg.approvedMods.begin(), cfg.approvedMods.end()}; }

    void start_scan(bool thenPlay) {
        if (scan) {
            playAfterScan = playAfterScan || thenPlay;
            return;
        }
        playAfterScan = thenPlay;
        ModScanJob job{P(cfg.gameDir), approved(), knownSha512, hashCache};
        auto slot = std::make_shared<ScanSlot>();
        scan = slot;
        std::thread([slot, job] {
            ModScanResult r = mod_scan(job);
            std::lock_guard<std::mutex> lk(slot->m);
            slot->result = std::move(r);
            slot->done = true;
            glfwPostEmptyEvent();
        }).detach();  // launcher kapanırken beklenmez; iş parçacığı yalnızca slot'a yazar
    }

    // Her karede çağrılır: biten taramayı işler.
    void poll_scan() {
        if (!scan) return;
        ModScanResult r;
        {
            std::lock_guard<std::mutex> lk(scan->m);
            if (!scan->done) return;
            r = std::move(scan->result);
        }
        scan.reset();
        knownSha512 = std::move(r.knownSha512);
        hashCache = std::move(r.hashCache);
        scanFresh = playAfterScan;  // yalnızca OYNA'nın başlattığı tarama o başlatmayı serbest bırakır
        if (r.lookupFailed) {
            add("Mod tarayıcısı: Modrinth'e ulaşılamadı (" + r.err + "); dış kaynaklı modlar doğrulanmadı.");
        } else if (!r.unverified.empty()) {
            std::string names;
            for (const auto& m : r.unverified) names += (names.empty() ? "" : ", ") + m.name;
            if (!cfg.askVirusTotal || vtSkipSession) {
                add("Mod tarayıcısı: Modrinth'te doğrulanmamış mod: " + names +
                    (cfg.askVirusTotal ? " (bu oturumda sorulmuyor)" : " (VirusTotal sorusu kapalı, Ayarlar)"));
            } else {
                vtAsk = std::move(r.unverified);
                vtAskOpen = true;
                add("Mod tarayıcısı: Modrinth'te doğrulanmamış mod: " + names);
                return;  // OYNA, soru yanıtlanınca sürer
            }
        } else if (r.checked > 0) {
            add("Mod tarayıcısı: " + std::to_string(r.checked) + " dış kaynaklı mod Modrinth'te doğrulandı (SHA-512).");
        }
        continue_play();
    }

    void continue_play() {
        if (!playAfterScan) return;
        playAfterScan = false;
        play();
    }

    void open_vt(const ModJar& m) {
        std::string err;
        const std::string url = virustotal_url(m.sha256);
        if (open_in_browser(url, err)) add("VirusTotal tarayıcıda açıldı: " + m.name);
        else add("VirusTotal açılamadı (" + m.name + "): " + err + " — adres: " + url);
    }

    // Soru penceresinin yanıtı: 0 Evet, 1 Hayır, 2 Şimdi Değil
    void answer_vt(int choice) {
        vtAskOpen = false;
        std::vector<ModJar> jars = std::move(vtAsk);
        vtAsk.clear();
        if (choice == 0) {
            for (auto& m : jars) {
                std::string err;
                if (!mod_hold(P(cfg.gameDir), m, err)) {
                    add("Mod bekletilemedi: " + err);
                    continue;
                }
                add("Mod bekletiliyor (yüklenmeyecek): " + m.name + " — SHA-256 " + m.sha256);
                open_vt(m);
                held.push_back(m);
            }
            playAfterScan = false, scanFresh = false;  // önce karar: Oyna sayfasında Modu Onayla / Devre Dışı Bırak
            add("VirusTotal sonucuna bakıp Oyna sayfasında 'Modu Onayla' ya da 'Devre Dışı Bırak' seç.");
            return;
        }
        if (choice == 1) {
            cfg.askVirusTotal = false;
            add(config_save(cfg) ? "VirusTotal sorusu kapatıldı (launcher.json; Ayarlar'dan geri açılır)."
                                 : "launcher.json yazılamadı");
        } else {
            vtSkipSession = true;
            add("VirusTotal sorusu bu oturum için atlandı.");
        }
        continue_play();
    }

    void approve_held(std::size_t i) {
        ModJar m = held[i];
        std::string err;
        if (!mod_release(P(cfg.gameDir), m, err)) {
            add("Mod onaylanamadı: " + err);
            return;
        }
        if (!approved().count(m.sha256)) cfg.approvedMods.push_back(m.sha256);
        add(config_save(cfg) ? "Mod onaylandı ve geri yüklendi: " + m.name : "Mod geri taşındı ama launcher.json yazılamadı");
        held.erase(held.begin() + static_cast<long>(i));
        scanFresh = false;
    }

    void disable_held(std::size_t i) {
        ModJar m = held[i];
        std::string err;
        if (!mod_disable(P(cfg.gameDir), m, err)) {
            add("Mod devre dışı bırakılamadı: " + err);
            return;
        }
        add("Mod devre dışı bırakıldı: mods/.hybrid_disabled/" + m.name);
        held.erase(held.begin() + static_cast<long>(i));
    }

    void load_held() {
        held = mod_list_held(P(cfg.gameDir));
        if (!held.empty())
            add("Mod tarayıcısı: " + std::to_string(held.size()) + " mod kararını bekliyor (Oyna sayfası).");
    }

    fs::path render_path() const { return P(cfg.gameDir) / "hybridengine" / "render.properties"; }
    fs::path eng_path() const { return P(cfg.gameDir) / "hybridengine" / "hybridengine.properties"; }
    fs::path bg_state_path() const { return P(cfg.gameDir) / "hybridengine" / "bg_state.txt"; }
    void check_pack() {
        pack = modpack_verify(P(cfg.gameDir), approved());
        add("Modpack: " + modpack_summary(pack));
    }
    // Kilit kuruluysa oyun yalnızca temiz paketle başlar; onarılamazsa başlatılmaz.
    bool enforce_pack() {
        pack = modpack_verify(P(cfg.gameDir), approved());
        if (!pack.hasManifest && pack.err.empty()) {
            add("Modpack kilidi kurulu degil (tools/install.ps1); kilitsiz baslatiliyor.");
            return true;
        }
        if (pack.clean()) {
            add("Modpack: " + modpack_summary(pack));
            return true;
        }
        add("Modpack onariliyor: " + modpack_summary(pack));
        std::string err;
        if (!modpack_repair(P(cfg.gameDir), pack, err, approved())) {
            add("Modpack onarilamadi, oyun baslatilmadi: " + err);
            return false;
        }
        add("Modpack onarildi: " + modpack_summary(pack));
        return true;
    }

    void add(const std::string& line) {
        char ts[16];
        const std::time_t t = std::time(nullptr);
        std::strftime(ts, sizeof(ts), "%H:%M:%S ", std::localtime(&t));
        log.push_back(ts + line);
        write_text(exe_dir() / "launcher.log", [&] {
            std::string all;
            for (const auto& l : log) all += l + "\n";
            return all;
        }());
    }
    void sync_from_cfg() {
        std::snprintf(name, sizeof(name), "%s", cfg.username.c_str());
        std::snprintf(java, sizeof(java), "%s", cfg.java.c_str());
        std::snprintf(mcDir, sizeof(mcDir), "%s", cfg.mcDir.c_str());
        std::snprintf(gameDir, sizeof(gameDir), "%s", cfg.gameDir.c_str());
        std::snprintf(version, sizeof(version), "%s", cfg.versionId.c_str());
        skin.slim = cfg.skinModel == "slim";
    }
    fs::path skin_path() const { return P(cfg.gameDir) / "hybridengine" / "skin.png"; }

    void save_skin() {
        std::string err;
        if (!skin.save_png(U(skin_path()), err)) {
            add(err);
            return;
        }
        cfg.skinModel = skin.slim ? "slim" : "classic";
        write_text(P(cfg.gameDir) / "hybridengine" / "skin_model.txt", cfg.skinModel + "\n");
        config_save(cfg);
        skin.changed = false;
        add("Skin kaydedildi (" + cfg.skinModel + "): " + U(skin_path()) + " — oyunda otomatik uygulanır.");
    }

    void play() {
        std::vector<std::string> argv;
        std::string err, warn;
        if (!build_command(cfg, argv, err, warn)) {
            add("Başlatılamadı: " + err);
            return;
        }
        // Mod tarayıcısı: dış kaynaklı jar'lar Modrinth'te doğrulanır; doğrulanmayan için soru (oyun bekler).
        if (vtAskOpen) {
            add("Önce doğrulanmamış mod sorusunu yanıtla.");
            return;
        }
        if (scan || !scanFresh) {
            if (!scan) add("Modlar taranıyor (Modrinth SHA-512)...");
            start_scan(true);
            return;
        }
        scanFresh = false;  // bir sonraki OYNA yeniden tarar (önbellekten; yalnızca yeni jar'lar sorulur)
        if (!warn.empty()) add(warn);
        if (!held.empty())
            add(std::to_string(held.size()) + " mod VirusTotal kararı beklediği için yüklenmeyecek.");
        if (!enforce_pack()) return;
        if (skin.changed) save_skin();
        // launcher.json'daki Ultra benchmark seçimi mod ayarına aktarılır (dosya elle değiştirilmiş olabilir).
        // Var olup okunamayan render.properties'e yazılmaz; dosya yoksa ve seçim kapalıysa mod varsayılanı zaten kapalı.
        {
            const char* want = cfg.benchSkyOnly ? "true" : "false";
            std::error_code ec;
            const bool readable = render.load(render_path()) || !fs::exists(render_path(), ec);
            if (readable && render.get("benchmark.skyOnly", "false") != want) {
                render.set("benchmark.skyOnly", want);
                add(render.save(render_path()) ? std::string("Kaydedildi: benchmark.skyOnly = ") + want
                                               : std::string("render.properties yazılamadı"));
            }
        }
        viaLoaded = false;  // onarım ViaFabricPlus jar'ını yeni kurmuş olabilir
        // Linux Oyun Modu: Feral GameMode (gamemoderun) varsa oyun onunla sarmalanır; yoksa nice -5 denenir
        // (oyun bu thread'in nice değerini devralır). Ses sunucuları ve müzik uygulamaları mod tarafında korunur.
        int oldNice = 0;
        bool niced = false;
        if (!is_windows() && eng.get("bg.gameMode", "false") == "true") {
            const std::string gm = find_in_path("gamemoderun");
            if (!gm.empty()) {
                argv.insert(argv.begin(), gm);
                add("Oyun Modu: gamemoderun ile başlatılıyor (" + gm + ")");
            } else {
                std::string nerr;
                niced = set_thread_nice(-5, oldNice, nerr);
                add(niced ? std::string("Oyun Modu: gamemoderun yok; oyun nice -5 ile başlatılıyor")
                          : "Oyun Modu: gamemoderun yok, nice -5 için yetki yok (" + nerr + "); normal öncelik");
            }
        }
        const long pid = spawn_detached(argv, P(cfg.gameDir), exe_dir() / "game_output.log", err, true);  // ABOVE_NORMAL
        if (niced) {
            int ignored = 0;
            std::string nerr;
            set_thread_nice(oldNice, ignored, nerr);  // nice'ı geri yükseltmek her zaman izinli
        }
        if (!pid) {
            add("Başlatılamadı: " + err);
            return;
        }
        lastPid = pid;
        // Oyun sert çökerse askıdaki süreçleri bekçi çözer (launcher kapansa da sürer).
        if (is_windows() && eng.get("bg.enabled", "true") != "false") {
            std::string werr;
            if (!bg_watch_spawn(pid, bg_state_path(), werr)) add("Oyun Modu bekçisi başlatılamadı: " + werr);
        }
        add("Oyun başlatıldı (PID " + std::to_string(pid) + ", " + cfg.username + ", " + cfg.versionId + ", -Xmx" +
            std::to_string(cfg.xmxMb) + "M, " + std::to_string(cfg.gameWidth) + "x" + std::to_string(cfg.gameHeight) +
            ")");
    }
};

App* g_app = nullptr;

void on_drop(GLFWwindow*, int count, const char** paths) {
    if (!g_app || count < 1) return;
    std::snprintf(g_app->skin.pathBuf, sizeof(g_app->skin.pathBuf), "%s", paths[0]);
    std::string err;
    g_app->skin.status = g_app->skin.load_png(paths[0], err) ? std::string("Yüklendi: ") + paths[0] : err;
}

bool g_animating = false;  // sayfa geçişi sürerken olay beklenmez (akıcı çizim)

// Serbest aralıklar: mod tarafıyla aynı (RenderScale.MIN_SCALE/MAX_SCALE/MAX_BIAS, FrameGen.MIN_FACTOR/MAX_FACTOR).
constexpr int kScaleMin = 5, kScaleMax = 100, kFactorMin = 2, kFactorMax = 8;
constexpr float kBiasMax = 4.f;

int parse_int(const std::string& s, int def) {
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    return end == s.c_str() ? def : static_cast<int>(v);
}
float parse_float(const std::string& s, float def) {
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    return end == s.c_str() ? def : v;
}
std::string fmt2(float v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%.2f", v);
    return b;
}

// Dosyayı yeniden okuyup tek anahtarı yazar: mod (F6/F7, yeni anahtarlar) dosyayı değiştirmiş olabilir.
// Var olup okunamayan dosya kaydedilmez (load içeriği boşaltır; kaydetmek diğer ayarları silerdi).
void commit_prop(App& a, Props& p, const fs::path& path, const std::string& key, const std::string& val) {
    std::error_code ec;
    if (!p.load(path) && fs::exists(path, ec)) {
        a.add(U(path.filename()) + " okunamadı, kaydedilmedi");
        return;
    }
    p.set(key, val);
    a.add(p.save(path) ? "Kaydedildi: " + key + " = " + val + " (açık oyunda yeniden başlatınca geçerli)"
                       : U(path.filename()) + " yazılamadı");
}

// ViaFabricPlus hedef sürümü. Değer dosyadan okunur (oyun içinde seçilen de görünür), seçim hemen yazılır.
void proto_combo(App& a) {
    const fs::path gd = P(a.cfg.gameDir);
    if (!a.viaLoaded) {
        a.viaInstalled = via_installed(gd);
        a.viaCur = via_read(gd);
        a.viaLoaded = true;
    }
    if (!a.viaInstalled) {
        ImGui::TextDisabled("ViaFabricPlus kurulu değil (modpack doğrulanınca kurulur)");
        return;
    }
    int cur = a.viaCur.empty() ? 0 : -1;  // dosya yoksa ViaFabricPlus yerel sürümü kullanır
    for (int i = 0; i < kProtoCount; ++i)
        if (a.viaCur == kProtoOptions[i].name) cur = i;
    const std::string other = "Oyun içinde seçilen: " + a.viaCur;
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##proto", cur >= 0 ? kProtoOptions[cur].label : other.c_str())) {
        for (int i = 0; i < kProtoCount; ++i) {
            if (ImGui::Selectable(kProtoOptions[i].label, i == cur) && i != cur) {
                std::string err;
                if (via_write(gd, kProtoOptions[i].name, err)) {
                    a.viaCur = kProtoOptions[i].name;
                    a.add(std::string("Sunucu sürümü: ") + kProtoOptions[i].label +
                          " (ViaFabricPlus; açık oyunda yeniden başlatınca geçerli)");
                } else {
                    a.add(err);
                }
            }
        }
        ImGui::EndCombo();
    }
    hint("İstemci 1.21.7 kalır; 1.21.7 ve daha eski sunuculara bağlanır. Çeviri ağ iş parçacığında yapılır.");
}

// Oyun penceresi boyutu: launcher.json'a (gameWidth/gameHeight) yazılır, başlatırken --width/--height olur.
struct ResOption {
    const char* label;
    int w, h;
};
constexpr ResOption kResOptions[] = {
    {"Varsayılan (1280x720)", 1280, 720}, {"1920x1080", 1920, 1080}, {"1280x720", 1280, 720},
    {"800x600", 800, 600},                {"640x480", 640, 480},
};
constexpr int kResCount = static_cast<int>(sizeof(kResOptions) / sizeof(kResOptions[0]));

void res_combo(App& a) {
    int cur = -1;  // 1280x720 ilk eşleşen "Varsayılan" olarak görünür (aynı değer)
    for (int i = 0; i < kResCount && cur < 0; ++i)
        if (a.cfg.gameWidth == kResOptions[i].w && a.cfg.gameHeight == kResOptions[i].h) cur = i;
    const std::string other = std::to_string(a.cfg.gameWidth) + "x" + std::to_string(a.cfg.gameHeight);
    row("Oyun çözünürlüğü");
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##cozunurluk", cur >= 0 ? kResOptions[cur].label : other.c_str())) {
        for (int i = 0; i < kResCount; ++i) {
            if (ImGui::Selectable(kResOptions[i].label, i == cur) && i != cur) {
                a.cfg.gameWidth = kResOptions[i].w;
                a.cfg.gameHeight = kResOptions[i].h;
                a.add(config_save(a.cfg) ? std::string("Oyun çözünürlüğü: ") + kResOptions[i].label +
                                               " (sonraki başlatmada geçerli)"
                                         : "launcher.json yazılamadı");
            }
        }
        ImGui::EndCombo();
    }
    hint("Oyun penceresinin açılış boyutu. Oyun tam ekran ayarındaysa pencere boyutu kullanılmaz.");
}

// ---- Sayfalar ----
void page_play(App& a) {
    page_header("Oyna", "Oyuncu adını ve belleği ayarla, ardından oyunu başlat.");

    card_begin("##profil", "Profil");
    row("Oyuncu adı");
    ImGui::SetNextItemWidth(kCtrlW - 110);
    ImGui::InputText("##ad", a.name, sizeof(a.name), ImGuiInputTextFlags_CharsNoBlank);
    ImGui::SameLine();
    const bool ok = valid_username(a.name);
    ImGui::BeginDisabled(!ok || a.cfg.username == a.name);
    if (ImGui::Button("Kaydet##ad", ImVec2(100, 0))) {
        a.cfg.username = a.name;
        config_save(a.cfg);
        a.add("Oyuncu adı: " + a.cfg.username + " (çevrimdışı UUID " + offline_uuid(a.cfg.username) + ")");
    }
    ImGui::EndDisabled();
    if (!ok) {
        ImGui::Indent(kLabelW - kCardPadX);
        ImGui::TextColored(kWarn, "3-16 karakter: harf, rakam, alt çizgi");
        ImGui::Unindent(kLabelW - kCardPadX);
    }
    row("Bellek");
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::SliderInt("##bellek", &a.cfg.xmxMb, 1024, 16384, "%d MB", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) config_save(a.cfg);
    row("Sürüm");
    ImGui::TextUnformatted(a.cfg.versionId.c_str());
    row("Sunucu sürümü");
    proto_combo(a);
    row("Oyun klasörü");
    muted_wrapped(a.cfg.gameDir.c_str());
    card_end();

    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushFont(g_font.large);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8);
    const bool play = accent_button("OYNA", ImVec2(260, 56));
    ImGui::PopStyleVar();
    ImGui::PopFont();
    if (play) a.play();
    ImGui::SameLine(0, 22);
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, 2));
    if (a.lastPid) {
        ImGui::TextUnformatted("Oyun başlatıldı");
        ImGui::TextDisabled("PID %ld", a.lastPid);
    } else {
        ImGui::TextUnformatted("Hazır");
        ImGui::TextDisabled("Modpack başlatmadan önce doğrulanır.");
    }
    ImGui::EndGroup();

    if (!a.held.empty()) {
        ImGui::Dummy(ImVec2(0, 8));
        card_begin("##bekleyen", "Kararını bekleyen modlar",
                   "Modrinth'te doğrulanmadı. VirusTotal sonucuna bakıp karar ver; o zamana kadar mod yüklenmez "
                   "(mods/.hybrid_hold/).");
        for (std::size_t i = 0; i < a.held.size(); ++i) {
            const ModJar& m = a.held[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TextUnformatted(m.name.c_str());
            ImGui::TextDisabled("SHA-256 %s", m.sha256.c_str());
            if (ImGui::Button("VirusTotal'da aç")) a.open_vt(m);
            ImGui::SameLine();
            const bool approve = accent_button("Modu Onayla", ImVec2(0, 0));
            ImGui::SameLine();
            const bool disable = ImGui::Button("Devre Dışı Bırak");
            ImGui::PopID();
            if (approve || disable) {
                approve ? a.approve_held(i) : a.disable_held(i);
                break;  // liste değişti
            }
            if (i + 1 < a.held.size()) ImGui::Separator();
        }
        card_end();
    }

    ImGui::Dummy(ImVec2(0, 8));
    card_begin("##gunluk", "Günlük", nullptr, std::max(170.f, ImGui::GetContentRegionAvail().y));
    ImGui::BeginChild("##gunlukic");
    ImGui::PushStyleColor(ImGuiCol_Text, kLogText);
    for (const auto& l : a.log) ImGui::TextWrapped("%s", l.c_str());
    ImGui::PopStyleColor();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::EndChild();
}

// 6.4 ayarları (mod: render/RenderScale okur; oyunda F6 ölçek, F7 CAS) + 6.2 kare üretimi (F8).
// Değer sürüklenirken bellekte tutulur, bırakılınca (ya da -/+ ile) dosyaya yazılır.
void page_perf(App& a) {
    page_header("Performans", "Değerler serbestçe ayarlanır ve hemen kaydedilir. Etkisi sahneye ve donanıma "
                              "bağlıdır; oyundaki FPS göstergesiyle ölçerek karar ver.");
    Props& r = a.render;
    Props& e = a.eng;
    bool commit = false;

    card_begin("##goruntu", "Görüntü", "Dünya çözünürlüğü ve doku ayarları. Arayüz her zaman tam çözünürlükte çizilir.");
    int scale = std::clamp(parse_int(r.get("render.scale", "100"), 100), kScaleMin, kScaleMax);
    row("Render ölçeği");
    if (slider_int_step("olcek", &scale, kScaleMin, kScaleMax, "%%%d", commit))
        r.set("render.scale", std::to_string(scale));
    if (commit) commit_prop(a, r, a.render_path(), "render.scale", std::to_string(scale));
    hint("Düşük ölçek yalnızca GPU darboğazında kare süresini kısaltır. Oyunda F6 hazır basamaklar arasında geçer.");

    bool cas = r.get("render.cas", "true") != "false";
    row("CAS keskinleştirme");
    if (ImGui::Checkbox("##cas", &cas)) commit_prop(a, r, a.render_path(), "render.cas", cas ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", cas ? "Açık" : "Kapalı");
    float sharp = std::clamp(parse_float(r.get("render.casSharpness", "0.60"), 0.6f), 0.f, 1.f);
    row("Keskinlik");
    ImGui::BeginDisabled(!cas);
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::SliderFloat("##keskinlik", &sharp, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        r.set("render.casSharpness", fmt2(sharp));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, r, a.render_path(), "render.casSharpness", fmt2(sharp));
    ImGui::EndDisabled();
    hint("CAS, ölçek %100'ün altındayken büyütme adımında uygulanır. Oyunda F7 ile açılıp kapanır.");

    bool autoBias = r.get("render.lodBias", "0") == "auto";
    float bias = autoBias ? 0.f : std::clamp(parse_float(r.get("render.lodBias", "0"), 0.f), 0.f, kBiasMax);
    row("Mipmap LOD bias");
    ImGui::BeginDisabled(autoBias);
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::SliderFloat("##lod", &bias, 0.f, kBiasMax, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        r.set("render.lodBias", fmt2(bias));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, r, a.render_path(), "render.lodBias", fmt2(bias));
    ImGui::EndDisabled();
    ImGui::SameLine(0, 16);
    if (ImGui::Checkbox("Otomatik", &autoBias))
        commit_prop(a, r, a.render_path(), "render.lodBias", autoBias ? "auto" : "0");
    hint("Yüksek değer uzak blok dokularını bulanıklaştırır. Otomatik: yük durumuna göre 0-1 arası.");

    bool noStars = r.get("sky.disableStars", "true") != "false";
    row("Yıldızları kapat");
    if (ImGui::Checkbox("##yildiz", &noStars))
        commit_prop(a, r, a.render_path(), "sky.disableStars", noStars ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", noStars ? "Açık" : "Kapalı");
    hint("Gece gökyüzündeki yıldızlar çizilmez. Güneş, ay ve gün döngüsü değişmez.");

    // launcher.json (benchmarkSkyOnly) asıl kayıt; mod render.properties'teki benchmark.skyOnly'yi okur.
    bool ultra = a.cfg.benchSkyOnly;
    row("Benchmark");
    if (ImGui::Checkbox("Ultra benchmark modu (dünya çizimini atla)##ultra", &ultra)) {
        a.cfg.benchSkyOnly = ultra;
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
        commit_prop(a, r, a.render_path(), "benchmark.skyOnly", ultra ? "true" : "false");
    }
    hint("Yalnızca tavan FPS testi içindir; dünya ve varlık çizimini atlar. Tek oyunculu dünyada varlık, parçacık ve sunucu tick'leri de durur; oyuncu hareket edebilir.");

    res_combo(a);
    card_end();

    // Varsayılanlar modunkiyle aynı (HybridEngineClient: framegen.enabled=true, framegen.factor=3).
    card_begin("##kare", "Kare üretimi",
               "Gerçek kareler arasına dönüş reprojeksiyonuyla ek kare sunar. Yalnızca VSync kapalıyken çalışır; "
               "oyunda F8 ile açılıp kapanır.");
    bool fg = e.get("framegen.enabled", "true") == "true";
    row("Durum");
    if (ImGui::Checkbox("##fg", &fg)) commit_prop(a, e, a.eng_path(), "framegen.enabled", fg ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", fg ? "Açık" : "Kapalı");
    int factor = std::clamp(parse_int(e.get("framegen.factor", "3"), 3), kFactorMin, kFactorMax);
    row("Çarpan");
    ImGui::BeginDisabled(!fg);
    if (slider_int_step("carpan", &factor, kFactorMin, kFactorMax, "x%d", commit))
        e.set("framegen.factor", std::to_string(factor));
    if (commit) commit_prop(a, e, a.eng_path(), "framegen.factor", std::to_string(factor));
    ImGui::EndDisabled();
    hint("Ek kareler girdi gecikmesini azaltmaz ve her biri gerçek kare süresine bir sunum maliyeti ekler. "
         "x4 üstünde ek kareler kare içinde eşit aralıklı dağıtılamaz.");
    card_end();

    // Mod varsayılanı present.limit=auto (HybridEngineClient). Listede olmayan elle yazılmış Hz değeri korunur.
    card_begin("##sinir", "Ekrana gönderim sınırı",
               "VSync kapalıyken ekrana gönderimi ekran yenileme hızıyla sınırlar; açıkken kare üretimi devre dışı kalır.");
    static const char* limits[] = {"0", "auto", "60", "120", "144", "240"};
    static const char* limitNames[] = {"Kapalı", "Otomatik (ekran Hz)", "60 Hz", "120 Hz", "144 Hz", "240 Hz"};
    const std::string curLimit = e.get("present.limit", "auto");
    int li = -1;
    for (int i = 0; i < 6; ++i)
        if (curLimit == limits[i]) li = i;
    row("Sınır");
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::Combo("##sinir", &li, limitNames, 6)) commit_prop(a, e, a.eng_path(), "present.limit", limits[li]);
    if (li < 0) hint(("Dosyadaki özel değer: " + curLimit).c_str());
    card_end();

    // Mod varsayılanları: bg.gameMode=false, bg.whitelist="" (HybridEngineClient). Beyaz liste odak çıkınca yazılır.
    card_begin("##oyunmodu", "Oyun Modu",
               "Oyun öndeyken tarayıcı, başlatıcı ve güncelleyiciler askıya alınır; ses çalanlar, müzik uygulamaları "
               "ve beyaz listedekilere dokunulmaz. Oyundan çıkınca hepsi çözülür.");
    bool gm = e.get("bg.gameMode", "false") == "true";
    row("Arka planı dondur");
    if (ImGui::Checkbox("##gm", &gm)) commit_prop(a, e, a.eng_path(), "bg.gameMode", gm ? "true" : "false");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", gm ? "Açık" : "Kapalı");
    static char wl[512];
    static bool wlInit = false;
    if (!wlInit) std::snprintf(wl, sizeof(wl), "%s", e.get("bg.whitelist", "").c_str()), wlInit = true;
    row("Beyaz liste");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##wl", "ornek.exe, baska.exe", wl, sizeof(wl));
    if (ImGui::IsItemDeactivatedAfterEdit()) commit_prop(a, e, a.eng_path(), "bg.whitelist", wl);
    if (e.get("bg.enabled", "true") == "false") {
        ImGui::Indent(kLabelW - kCardPadX);
        ImGui::TextColored(kWarn, "bg.enabled=false: Oyun Modu etkisiz.");
        ImGui::Unindent(kLabelW - kCardPadX);
    }
    card_end();

    card_begin("##modpack", "Kilitli modpack",
               "OYNA'ya basınca otomatik doğrulanır ve onarılır. Fazla jar'lar silinmez: mods/.hybrid_disabled/");
    const PackStatus& st = a.pack;
    ImGui::TextColored(st.clean() ? kOk : kWarn, "%s", modpack_summary(st).c_str());
    if (ImGui::Button("Doğrula", ImVec2(110, 0))) a.check_pack();
    ImGui::SameLine();
    ImGui::BeginDisabled(!st.hasManifest || st.clean());
    if (ImGui::Button("Onar", ImVec2(110, 0))) {
        std::string err;
        a.add(modpack_repair(P(a.cfg.gameDir), a.pack, err, a.approved()) ? "Modpack onarıldı: " + modpack_summary(a.pack)
                                                            : "Onarılamadı: " + err);
    }
    ImGui::EndDisabled();
    if (!st.bad.empty() && ImGui::TreeNode("Farklı dosyalar", "Farklı dosyalar (%d)", static_cast<int>(st.bad.size()))) {
        for (const auto& b : st.bad) ImGui::BulletText("%s", b.c_str());
        ImGui::TreePop();
    }
    card_end();
}

void page_skin(App& a) {
    page_header("Skin", "64x64 skin düzenleyici ve 3B önizleme. PNG dosyasını pencereye sürükleyerek de yükleyebilirsin.");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 7));  // araç paneli sıkı ama düzenli
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 5));
    bool save = false;
    a.skin.draw_ui(a.cfg.gameDir, save);
    ImGui::PopStyleVar(3);
    if (save) a.save_skin();
}

void page_settings(App& a) {
    page_header("Ayarlar", "Java ve oyun yolları. Değerler kurulumda otomatik yazılır; yalnızca gerekirse değiştir.");
    card_begin("##yollar", "Yollar");
    auto path_row = [](const char* label, const char* id, char* buf, std::size_t n) {
        row(label);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText(id, buf, n);
    };
    path_row("Java", "##java", a.java, sizeof(a.java));
    path_row(".minecraft", "##mc", a.mcDir, sizeof(a.mcDir));
    path_row("Oyun klasörü", "##oyun", a.gameDir, sizeof(a.gameDir));
    path_row("Sürüm", "##surum", a.version, sizeof(a.version));
    ImGui::Dummy(ImVec2(0, 2));
    if (accent_button("Kaydet", ImVec2(120, 0))) {
        a.cfg.java = a.java, a.cfg.mcDir = a.mcDir, a.cfg.gameDir = a.gameDir, a.cfg.versionId = a.version;
        a.add(config_save(a.cfg) ? "Ayarlar kaydedildi: " + U(config_path()) : "Ayarlar yazılamadı");
    }
    muted_wrapped(("Ayar dosyası: " + U(config_path())).c_str());
    card_end();

    card_begin("##modguvenlik", "Mod güvenliği",
               "Dış kaynaklı jar'lar OYNA'dan önce Modrinth'te SHA-512 ile aranır. Bulunamayan için VirusTotal "
               "kendi tarayıcında açılır; API anahtarı ya da ara sunucu kullanılmaz.");
    bool ask = a.cfg.askVirusTotal;
    row("VirusTotal sorusu");
    if (ImGui::Checkbox("##vtsor", &ask)) {
        a.cfg.askVirusTotal = ask;
        if (ask) a.vtSkipSession = false;
        a.add(config_save(a.cfg) ? std::string("VirusTotal sorusu: ") + (ask ? "açık" : "kapalı")
                                 : std::string("launcher.json yazılamadı"));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ask ? "Açık" : "Kapalı (\"Hayır\" yanıtı)");
    row("Onaylı modlar");
    ImGui::Text("%d", static_cast<int>(a.cfg.approvedMods.size()));
    ImGui::SameLine(0, 16);
    ImGui::BeginDisabled(a.cfg.approvedMods.empty());
    if (ImGui::Button("Onayları temizle")) {
        a.cfg.approvedMods.clear();
        a.add(config_save(a.cfg) ? "Onaylı mod listesi temizlendi; bir sonraki OYNA'da yeniden sorulur."
                                 : "launcher.json yazılamadı");
    }
    ImGui::EndDisabled();
    card_end();
}

// "Modrinth'te doğrulanmamış mod" sorusu: hangi sayfada olursa olsun ortada açılır.
void vt_modal(App& a) {
    if (a.vtAskOpen && !ImGui::IsPopupOpen("Doğrulanmamış mod")) ImGui::OpenPopup("Doğrulanmamış mod");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10, 8));
    const bool open = ImGui::BeginPopupModal("Doğrulanmamış mod", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(2);
    if (!open) return;
    ImGui::TextWrapped("Modrinth'te doğrulanmamış mod tespit edildi. Kendi tarayıcınız üzerinden VirusTotal ile "
                       "kontrol edilsin mi?");
    ImGui::Dummy(ImVec2(0, 4));
    for (const auto& m : a.vtAsk) ImGui::BulletText("%s", m.name.c_str());
    ImGui::Dummy(ImVec2(0, 6));
    int choice = -1;
    if (accent_button("Evet", ImVec2(150, 0))) choice = 0;
    ImGui::SameLine();
    if (ImGui::Button("Hayır", ImVec2(150, 0))) choice = 1;
    ImGui::SameLine();
    if (ImGui::Button("Şimdi Değil", ImVec2(150, 0))) choice = 2;
    if (choice >= 0) {
        ImGui::CloseCurrentPopup();
        a.answer_vt(choice);
    }
    ImGui::EndPopup();
}

// ---- Çerçeve: sol menü + içerik ----
bool nav_item(const char* label, bool selected) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 40.f;
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    if (selected || hov)
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(selected ? kCard : lighten(kSide, 0.025f)), 8.f);
    if (selected)
        dl->AddRectFilled(ImVec2(p.x, p.y + 11), ImVec2(p.x + 3, p.y + h - 11), ImGui::GetColorU32(kAccent), 2.f);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(p.x + 18, p.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(selected || hov ? kText : kMuted), label);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return pressed;
}

constexpr const char* kPages[] = {"Oyna", "Skin", "Performans", "Ayarlar"};

void sidebar(App& a, int& page, double& pageAt) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSide);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 26));
    ImGui::BeginChild("##yan", ImVec2(kSideW, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    ImGui::Indent(6);
    ImGui::PushFont(g_font.large);
    ImGui::TextUnformatted("Photon Pulse");
    ImGui::PopFont();
    ImGui::TextDisabled("Launcher (PPL)  %s", hl::kLauncherVersion);
    ImGui::Unindent(6);
    ImGui::Dummy(ImVec2(0, 18));

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4));
    for (int i = 0; i < 4; ++i)
        if (nav_item(kPages[i], page == i) && page != i) page = i, pageAt = glfwGetTime();
    ImGui::PopStyleVar();

    // Alt bilgi: oyuncu ve modpack durumu
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 26 - lh * 3);
    ImGui::Indent(6);
    ImGui::TextDisabled("Oyuncu");
    ImGui::TextUnformatted(a.cfg.username.c_str());
    const PackStatus& st = a.pack;
    if (!st.hasManifest && st.err.empty()) ImGui::TextDisabled("Modpack kilidi kurulu değil");
    else if (st.clean()) ImGui::TextColored(kOk, "Modpack doğrulandı");
    else ImGui::TextColored(kWarn, "Modpack onarım gerekiyor");
    ImGui::Unindent(6);
    ImGui::EndChild();
    // Menü ile içerik arasında ince ayraç
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(mx.x - 1, mn.y), ImVec2(mx.x - 1, mx.y), ImGui::GetColorU32(kBorder));
}

void draw_frame(App& a, int& page, double& pageAt, bool instant) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##ana", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    sidebar(a, page, pageAt);
    ImGui::SameLine(0, 0);

    // Sayfa geçişi: 160 ms yumuşak belirme + hafif kayma
    const float t = instant ? 1.f : std::clamp(static_cast<float>((glfwGetTime() - pageAt) / 0.16), 0.f, 1.f);
    const float ease = 1.f - (1.f - t) * (1.f - t) * (1.f - t);
    g_animating = t < 1.f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36, 30));
    ImGui::BeginChild("##icerik", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.f * (1.f - ease));
    switch (page) {
    case 0: page_play(a); break;
    case 1: page_skin(a); break;
    case 2: page_perf(a); break;
    default: page_settings(a); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    vt_modal(a);
    ImGui::End();
}

} // namespace

// Test modları: --dry-run (oyun komutunu launcher_dryrun.txt'ye yazar, başlatmaz),
// --shot <png> <sekme 0-3> (3 = Performans) (birkaç kare çizip ekran görüntüsünü kaydeder ve çıkar).
static int dry_run() {
    Config c;
    std::string err, warn;
    config_load(c, err);
    std::vector<std::string> argv;
    std::string out;
    if (!build_command(c, argv, err, warn)) out = "HATA: " + err + '\n';
    out += warn;
    for (const auto& a : argv) out += a + '\n';
    write_text(exe_dir() / "launcher_dryrun.txt", out);
    return argv.empty() ? 1 : 0;
}

// --pack-check <gameDir> / --pack-repair <gameDir>: kilit sonucunu launcher_pack.txt'ye yazar (0 = temiz).
static int pack_cli(const char* game, bool repair) {
    Config c;
    std::string cerr;
    config_load(c, cerr);  // launcher.json approvedMods: onaylı jar'lar fazla sayılmaz
    const std::set<std::string> approved(c.approvedMods.begin(), c.approvedMods.end());
    PackStatus st = modpack_verify(P(game), approved);
    std::string out = "once: " + modpack_summary(st) + "\n", err;
    for (const auto& b : st.bad) out += "  " + b + "\n";
    if (repair && !st.clean())
        out += modpack_repair(P(game), st, err, approved) ? "onarildi: " + modpack_summary(st) + "\n" : "HATA: " + err + "\n";
    write_text(exe_dir() / "launcher_pack.txt", out);
    return st.clean() ? 0 : 1;
}

int main(int argc, char** argv) {
    const char* shot = nullptr;
    int shotTab = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dry-run") == 0) return dry_run();
        if (std::strcmp(argv[i], "--watch") == 0) return bg_watch_main();
        if (std::strcmp(argv[i], "--pack-check") == 0 && i + 1 < argc) return pack_cli(argv[i + 1], false);
        if (std::strcmp(argv[i], "--pack-repair") == 0 && i + 1 < argc) return pack_cli(argv[i + 1], true);
        if (std::strcmp(argv[i], "--shot") == 0 && i + 2 < argc) shot = argv[i + 1], shotTab = std::atoi(argv[i + 2]);
    }
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    GLFWwindow* win = glfwCreateWindow(1280, 800, (std::string(hl::kLauncherName) + " " + hl::kLauncherVersion).c_str(), nullptr, nullptr);
    if (!win) {
        glfwTerminate();
        return 1;
    }
    glfwSetWindowSizeLimits(win, 960, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);  // launcher'da VSync: boşta GPU yakmasın

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    style();
    load_fonts();
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    static App app;  // SkinEditor ~600 KB (geri alma halkası): yığında değil
    g_app = &app;
    std::string err;
    if (!config_load(app.cfg, err)) app.add(err);
    app.sync_from_cfg();
    std::string skinErr;
    std::error_code ec;
    if (fs::exists(app.skin_path(), ec) && app.skin.load_png(U(app.skin_path()), skinErr)) {
        app.skin.changed = false;
        app.skin.undoCount = 0;
    }
    std::snprintf(app.skin.pathBuf, sizeof(app.skin.pathBuf), "%s", U(app.skin_path()).c_str());
    glfwSetDropCallback(win, on_drop);
    app.add(std::string(hl::kLauncherName) + " " + hl::kLauncherVersion + " hazır. Oyuncu: " + app.cfg.username);
    if (app.cfg.benchSkyOnly)
        app.add("Ultra benchmark modu açık: oyunda dünya ve varlıklar çizilmez, oyun içi tick'ler durur (Performans > Görüntü).");
    app.render.load(app.render_path());
    app.eng.load(app.eng_path());
    // Önceki oyun çöktüyse ve bekçi de yoksa (ör. bilgisayar uyku/oturum kapanışı) donuk kalanları çöz.
    if (const int n = bg_recover_now(app.bg_state_path()); n > 0)
        app.add("Oyun Modu: önceki çalışmadan donuk kalan " + std::to_string(n) + " süreç çözüldü");
    else if (n < 0)
        app.add("Oyun Modu: bg_state.txt var ama engine.dll yüklenemedi; oyunu açınca mod geri alır");
    app.check_pack();
    app.load_held();
    if (!shot) app.start_scan(false);  // açılışta arka planda tara; doğrulanmayan varsa soru hemen çıkar

    // --shot sekme numaraları eski sırayla: 0 Oyna, 1 Skin, 2 Ayarlar, 3 Performans
    static const int kShotPage[] = {0, 1, 3, 2};
    int frame = 0, page = 0;
    double pageAt = -1.0;
    while (!glfwWindowShouldClose(win)) {
        glfwWaitEventsTimeout(shot || g_animating ? 0.0 : 0.05);  // boşta CPU yakmasın; geçişte akıcı
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        app.poll_scan();
        if (shot && frame < 2) page = kShotPage[std::clamp(shotTab, 0, 3)];
        draw_frame(app, page, pageAt, shot != nullptr);
        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(win, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(kBg.x, kBg.y, kBg.z, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shot && ++frame == 6) {
            std::vector<unsigned char> img(static_cast<std::size_t>(w) * h * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, img.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png(shot, w, h, 4, img.data(), w * 4);
            break;
        }
        glfwSwapBuffers(win);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
