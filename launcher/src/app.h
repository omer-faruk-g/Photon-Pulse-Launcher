// app.h — launcher durumu (App) ve sayfaların ortak yardımcıları. Sayfalar page_*.cpp dosyalarında.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "imgui.h"
#include "accounts.h"
#include "bgwatch.h"
#include "i18n.h"
#include "job.h"
#include "launch.h"
#include "perf_args.h"
#include "look.h"
#include "modpack.h"
#include "modscan.h"
#include "props.h"
#include "secure.h"
#include "skin.h"
#include "social.h"
#include "ui.h"
#include "versions.h"
#include "viaproto.h"
#include "vtscan.h"
#include "crashdoc.h"
#include "modhunt.h"
#include "gamewatch.h"
#include "modstore.h"
#include "engine_inst.h"
#include "benchcard.h"
#include "benchwatch.h"
#include "guard.h"
#include "updater.h"
#include "music_ui.h"
#include "discord_rpc.h"

namespace hl {

// OYNA öncesi mod hazırlığı (Job içinde): mod klasörü taranır, sürüm seçilir; apply ise sürüm kurulur,
// eksik bağımlılıklar indirilir ve kullanıcı modları profile eşitlenir.
struct App;
struct GfxProbe;  // gfx_select.h
void look_save(App& a);  // page_look.cpp: skin + pelerin + look.properties (OYNA öncesi de çağrılır)

struct ModPrep {
    ModPlan      plan;
    LaunchTarget target;
    std::string  selMc, selLoader, err;
};
fs::path category_mods_dir(const Config& c);  // v4.0: etkin kategorinin mod bırakma klasörü (yoksa oluşturulur)
bool prepare_mods(const Config& c, std::vector<std::string> candidates, bool apply, ModPrep& r, Job& job);

struct App;
// v3.3 (App'in satır içi yöntemlerinden çağrılır)
void write_hud_props(App& a);  // launcher.json HUD seçimleri -> hybridengine.properties (OYNA, HybridEngine profili)
void bench_watch_start(App& a, const std::string& gameDir);  // v4.0 page_analysis.cpp
void watch_game(App& a, ProcHandle proc, long pid, const std::string& gameDir, long long startAt, long long outOffset);
void gfx_prepare_mods(App& a);                      // v5.0 gfx_apply.cpp: OYNA öncesi VulkanMod / Sodium / Iris
void gfx_on_launch(App& a, const LaunchTarget& t);  // v5.0: 26.4 options.txt, son rota
void guard_stop(App& a);  // v6.3 page_guard.cpp

struct App {
    Config cfg;
    SkinEditor skin;
    LookUi look;  // v3.5 Görünüm sekmesi
    std::vector<std::string> log;
    char name[32] = {0};
    char java[1024] = {0};
    char mcDir[1024] = {0};
    char gameDir[1024] = {0};
    char version[128] = {0};
    long lastPid = 0;
    std::function<void()> onGameStart; // main.cpp: pencereyi simge durumuna küçültür (cfg.minimizeOnPlay)
    PackStatus pack;
    Props render;  // render.properties
    Props eng;     // hybridengine.properties (mod HybridEngineClient okur; satırlar ve yorumlar korunur)
    bool viaLoaded = false, viaInstalled = false;  // ViaFabricPlus (sunucu protokolü); OYNA sonrası yeniden okunur
    std::string viaCur;
    Job job;                          // tek seferlik arka plan işi (indirme, giriş, çeviri)
    std::vector<McVersion> versions;  // v7.2: Mojang listesindeki tüm sürümler (istek üzerine çekilir)
    bool versionsLoaded = false;
    std::string versionsErr;
    // v7.2 sürüm seçici süzgeci (Oyna sayfası): arama, snapshot, beta/alfa, sıralama.
    char mcQuery[32] = {};
    bool mcSnapshots = false, mcOld = false, mcOldestFirst = false;
    // Seçili sürümün Mojang türü (liste yüklenmediyse kararlı sayılır).
    std::string mc_type(const std::string& id) const {
        for (const auto& v : versions)
            if (v.id == id) return v.type;
        return "release";
    }
    ModPlan modPlan;                  // son mod taraması (Modlar sayfası)
    bool modsScanned = false;
    AccountStore accs;                // <mcDir>/photonpulse/accounts.bin (şifreli)
    std::vector<std::string> unlocked;  // bu oturumda şifresi girilmiş hesaplar (Şifreli/Mail)
    bool askUnlock = false;           // OYNA: kilitli hesap için şifre penceresi
    std::map<std::string, std::string> langTable;  // seçili dilin çevirileri (önbellek dosyasından)

    int langMissing = 0;  // seçili dilde çevirisi olmayan metin sayısı

    // ---- v3.2 VirusTotal köprüsü (bkz. vtscan.h) ----
    bool vtChecked = false;               // bu OYNA için Modrinth doğrulaması bitti
    bool vtSkipSession = false;           // "Şimdi Değil": yalnızca bu oturum
    bool vtAskOpen = false;               // soru penceresi
    std::vector<VtJar> vtAsk;             // sorudaki jar'lar
    std::vector<VtJar> held;              // <mod klasörü>/.hold — kullanıcı kararı bekleniyor
    std::set<std::string> knownSha512;    // bu oturumda Modrinth'te bulunanlar
    VtHashCache vtCache;

    // ---- v3.3 (bkz. page_store.cpp, page_crash.cpp) ----
    GameWatch watch;                      // oyun süreçlerinin çıkışını bekler (oyun sırasında 0 CPU)
    CrashDiag crash;                      // son çökme analizi
    bool crashOpen = false;               // çökme doktoru penceresi
    // ---- v7.7 Mod Avcısı (modhunt.h, page_hunt.cpp) ----
    ModHunt hunt;
    bool huntAsk = false;          // oyun çökmeden kapandı: "sorun yine oldu mu?"
    bool huntResultOpen = false;   // av bitti: sonuç penceresi
    bool huntPlayPending = false;  // sonraki tur: oyun kendiliğinden yeniden açılsın
    StoreUi store;                        // Modrinth mağaza durumu (arama kendi Job'unda)
    // ---- v3.4 arkadaşlar ve LAN paylaşımı (bkz. social.h, page_friends.cpp) ----
    Social social;
    // ---- v4.0 Mod FPS Analizi ve benchmark kartı (page_analysis.cpp) ----
    BenchWatch  benchWatch;      // oyun açıkken bench klasörü (işletim sistemi bildirimi, 0 CPU)
    BenchResult analysis;        // son analiz (oyun kapanınca okunur)
    std::string analysisDir;     // analizin oyun klasörü
    std::string lastCard;        // son kaydedilen kart
    void (*wakeFn)() = nullptr;  // main.cpp: glfwPostEmptyEvent
    GuardUi guard;         // v6.3 PPL Guard (Güvenlik sekmesi)
    Updater upd;           // v6.5 otomatik güncelleme (Ayarlar > Genel > Güncellemeler)
    MusicUi mus;           // v7.3 Müzik Merkezi (page_music.cpp)
    DiscordRpc discord;    // v7.4 Discord durum gösterimi
    std::string discord_id() const { return cfg.discordAppId.empty() ? std::string(discord_builtin_app_id()) : cfg.discordAppId; }
    void discord_idle() {
        if (!cfg.discordRpc) return;
        const Category* k = category_active(cfg);
        discord.set(T("Launcher'da"), k ? Ts("Kategori: ") + k->name : std::string(), 0);
    }
    std::string joinAddr;  // bir sonraki başlatmada doğrudan bağlanılacak sunucu (host:port); başlatınca silinir

    fs::path user_dir() const { return category_mods_dir(cfg); }
    // Oyunun gerçekten yüklediği tüm mod klasörleri: kategori klasörü + profilin mods/ klasörü (kurulum profilinde
    // modlar yalnızca ikincisindedir).
    std::vector<fs::path> mod_dirs() const {
        std::vector<fs::path> v = {user_dir()};
        const fs::path g = P(active_target(cfg).gameDir) / "mods";
        std::error_code ec;
        if (fs::is_directory(g, ec) && !fs::equivalent(g, v[0], ec)) v.push_back(g);
        return v;
    }
    std::set<std::string> approved() const { return {cfg.approvedMods.begin(), cfg.approvedMods.end()}; }

    // OYNA'nın ilk adımı: mod klasöründeki jar'lar Modrinth'te SHA-512 ile aranır (eşitlemeden önce).
    // Soru kapalıysa ya da bu oturumda atlandıysa ağa hiç çıkılmaz.
    void start_vt_check() {
        if (!cfg.askVirusTotal || vtSkipSession) {
            vtChecked = true;
            return play();
        }
        auto res = std::make_shared<VtScanResult>();
        job.start(T("Modlar doğrulanıyor (Modrinth)"),
                  [res, jb = VtScanJob{user_dir(), approved(), knownSha512, vtCache}](Job&) {
                      *res = vt_scan(jb);
                      return true;
                  },
                  [this, res](bool) {
                      knownSha512 = res->knownSha512;
                      vtCache = res->hashCache;
                      if (res->lookupFailed) {
                          add("Mod doğrulaması: Modrinth'e ulaşılamadı (" + res->err + "). Mod klasörü doğrulanmadı.");
                      } else if (!res->unverified.empty()) {
                          std::string names;
                          for (const auto& m : res->unverified) names += (names.empty() ? "" : ", ") + m.name;
                          add("Modrinth'te doğrulanmamış mod: " + names);
                          vtAsk = res->unverified;
                          vtAskOpen = true;
                          return;  // OYNA, soru yanıtlanınca sürer
                      } else if (res->checked > 0) {
                          add("Mod doğrulaması: " + std::to_string(res->checked) + " mod Modrinth'te bulundu (SHA-512).");
                      }
                      vtChecked = true;
                      play();
                  });
    }

    void open_vt(const VtJar& m) {
        std::string err;
        const std::string url = virustotal_url(m.sha256);
        if (open_in_browser(url, err)) add("VirusTotal tarayıcıda açıldı: " + m.name);
        else add("VirusTotal açılamadı (" + m.name + "): " + err + " — adres: " + url);
    }

    // VirusTotal dosyayı hiç görmediyse özet sayfası "Item not found" der: anahtarsız köprü dosyayı kendisi
    // yükleyemez. Yükleme sayfası tarayıcıda açılır, jar Gezgin'de seçili gösterilir; kullanıcı sürükleyip bırakır.
    void upload_vt(const VtJar& m) {
        std::string err;
        if (!open_in_browser("https://www.virustotal.com/gui/home/upload", err)) add("VirusTotal açılamadı: " + err);
        if (!reveal_file(m.path)) add("Dosya gösterilemedi: " + U(m.path));
        else add("VirusTotal yükleme sayfası açıldı. " + m.name + " dosyasını tarayıcıya sürükle.");
    }

    // Soru yanıtı: 0 Evet, 1 Hayır, 2 Şimdi Değil
    void answer_vt(int choice) {
        vtAskOpen = false;
        std::vector<VtJar> jars;
        jars.swap(vtAsk);
        if (choice == 0) {
            for (auto& m : jars) {
                std::string err;
                if (!vt_hold(user_dir(), m, err)) {
                    add("Mod bekletilemedi: " + err);
                    continue;
                }
                add("Mod bekletiliyor, oyuna eklenmeyecek: " + m.name + " (SHA-256 " + m.sha256 + ")");
                open_vt(m);
                held.push_back(m);
            }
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
        vtChecked = true;
        play();
    }

    void approve_held(std::size_t i) {
        VtJar m = held[i];
        std::string err;
        if (!vt_release(user_dir(), m, err)) return add("Mod onaylanamadı: " + err);
        if (!approved().count(m.sha256)) cfg.approvedMods.push_back(m.sha256);
        add(config_save(cfg) ? "Mod onaylandı, bir sonraki OYNA'da eklenir: " + m.name
                             : "Mod geri taşındı ama launcher.json yazılamadı");
        held.erase(held.begin() + static_cast<long>(i));
        modsScanned = false;
    }

    void disable_held(std::size_t i) {
        VtJar m = held[i];
        std::string err;
        if (!vt_disable(user_dir(), m, err)) return add("Mod devre dışı bırakılamadı: " + err);
        add("Mod devre dışı bırakıldı: " + U(m.path));
        held.erase(held.begin() + static_cast<long>(i));
    }

    void load_held() {
        held = vt_list_held(user_dir());
        if (!held.empty()) add(std::to_string(held.size()) + " mod VirusTotal kararını bekliyor (Oyna sayfası).");
    }

    // Dil: önbellek dosyası varsa ağsız yüklenir. Eksik metin varsa ve update (ya da hiç önbellek yoksa) Job ile çevrilir.
    void set_language(const std::string& code, bool update) {
        if (code == "tr") {
            i18n_set("tr", {});
            langTable.clear();
            langMissing = 0;
            if (cfg.language != "tr") cfg.language = "tr", config_save(cfg);
            return;
        }
        std::map<std::string, std::string> table;
        const fs::path file = i18n_path(cfg.homeGameDir, code);
        const bool cached = i18n_load(file, table);
        const int missing = i18n_missing(table);
        if (cached && (missing == 0 || !update)) {
            apply_language(code, std::move(table));
            return;
        }
        if (job.busy()) return;
        auto t = std::make_shared<std::map<std::string, std::string>>(std::move(table));
        auto err = std::make_shared<std::string>();
        job.start(T("Dil dosyası hazırlanıyor"),
                  [code, t, err, src = i18n_sources()](Job& j) { return i18n_translate(code, src, *t, j, *err); },
                  [this, code, file, t, err](bool ok) {
                      if (!ok) return add("Çeviri tamamlanamadı: " + *err);
                      if (!i18n_save(file, *t)) add("Dil dosyası yazılamadı: " + U(file));
                      apply_language(code, *t);
                      add("Dil: " + code + " (" + U(file) + ")");
                  });
    }
    void apply_language(const std::string& code, std::map<std::string, std::string> table) {
        langMissing = i18n_missing(table);
        langTable = table;
        i18n_set(code, std::move(table));
        if (cfg.language != code) cfg.language = code, config_save(cfg);
    }

    fs::path accounts_file() const { return accounts_path(cfg.mcDir); }
    // Hesap dosyasını açar; boşsa mevcut oyuncu adından bir Şifresiz hesap oluşturur.
    void load_accounts() {
        std::string err;
        if (!accounts_load(accounts_file(), accs, err)) {
            add("Hesap dosyası açılamadı (" + err + "); yeni dosya oluşturulmayacak: " + U(accounts_file()));
            accs = AccountStore{};
            accsBroken = true;
            Account a;  // yalnızca bellekte: oyun yine çevrimdışı açılabilsin
            a.id = "local";
            a.name = valid_username(cfg.username) ? cfg.username : "Player";
            a.uuid = offline_uuid(a.name);
            accs.list.push_back(a);
            accs.active = a.id;
            return;
        }
        bool dirty = false;
        if (accs.deviceFip.empty()) accs.deviceFip = "fip_" + random_hex(8), accs.deviceId = "ppl_" + random_hex(8), dirty = true;
        if (accs.list.empty()) {
            Account a;
            a.id = random_hex(8);
            a.name = valid_username(cfg.username) ? cfg.username : "Player";
            a.uuid = offline_uuid(a.name);
            accs.list.push_back(a);
            accs.active = a.id;
            dirty = true;
        }
        if (!accs.find(accs.active)) accs.active = accs.list.front().id, dirty = true;
        if (!cfg.mineskinKey.empty()) {  // v6.2: düz metin anahtar launcher.json'dan şifreli hesap dosyasına taşınır
            if (accs.mineskinKey.empty()) accs.mineskinKey = cfg.mineskinKey;
            cfg.mineskinKey.clear();
            config_save(cfg);
            add("MineSkin anahtarı launcher.json'dan şifreli hesap dosyasına taşındı");
            dirty = true;
        }
        if (dirty) save_accounts();
        sync_active_name();
    }
    bool accsBroken = false;  // dosya var ama açılamadı (başka kullanıcı/bozuk): üzerine yazılmaz
    void save_accounts() {
        if (accsBroken) return add("Hesap dosyası açılamadığı için değişiklik kaydedilmedi");
        std::string err;
        if (!accounts_save(accounts_file(), accs, err)) add("Hesaplar kaydedilemedi: " + err);
    }
    void sync_active_name() {
        const Account* a = accs.active_account();
        if (a && a->name != cfg.username) {
            cfg.username = a->name;
            std::snprintf(name, sizeof(name), "%s", cfg.username.c_str());
            config_save(cfg);
        }
    }
    bool is_unlocked(const std::string& id) const {
        return std::find(unlocked.begin(), unlocked.end(), id) != unlocked.end();
    }
    void select_account(const std::string& id) {
        if (!accs.find(id) || accs.active == id) return;
        accs.active = id;
        save_accounts();
        sync_active_name();
        add("Hesap: " + cfg.username);
    }

    fs::path render_path() const { return P(cfg.gameDir) / "hybridengine" / "render.properties"; }
    fs::path eng_path() const { return P(cfg.gameDir) / "hybridengine" / "hybridengine.properties"; }
    fs::path bg_state_path() const { return P(cfg.gameDir) / "hybridengine" / "bg_state.txt"; }
    void check_pack() {
        pack = modpack_verify(P(cfg.gameDir));
        add("Modpack: " + modpack_summary(pack));
    }
    // Kilit kuruluysa oyun yalnızca temiz paketle başlar; onarılamazsa başlatılmaz.
    bool enforce_pack() {
        pack = modpack_verify(P(cfg.gameDir));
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
        if (!modpack_repair(P(cfg.gameDir), pack, err)) {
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
        log.push_back(ts + redact_secrets(line));  // v6.2: jeton/anahtar günlüğe ve launcher.log'a düşmez
        write_text(data_file("launcher.log"), [&] {
            std::string all;
            for (const auto& l : log) all += l + "\n";
            return all;
        }());
    }
    void sync_from_cfg() {
        std::snprintf(name, sizeof(name), "%s", cfg.username.c_str());
        std::snprintf(java, sizeof(java), "%s", cfg.java.c_str());
        std::snprintf(mcDir, sizeof(mcDir), "%s", cfg.mcDir.c_str());
        std::snprintf(gameDir, sizeof(gameDir), "%s", cfg.homeGameDir.c_str());
        std::snprintf(version, sizeof(version), "%s", cfg.versionId.c_str());
        skin.slim = cfg.skinModel == "slim";
    }
    fs::path skin_path() const { return P(cfg.homeGameDir) / "hybridengine" / "skin.png"; }  // skin tüm kategorilerde ortak

    void save_skin() {
        std::string err;
        if (!skin.save_png(U(skin_path()), err)) {
            add(err);
            return;
        }
        cfg.skinModel = skin.slim ? "slim" : "classic";
        write_text(P(cfg.homeGameDir) / "hybridengine" / "skin_model.txt", cfg.skinModel + "\n");
        config_save(cfg);
        skin.changed = false;
        add("Skin kaydedildi (" + cfg.skinModel + "): " + U(skin_path()) + " — oyunda otomatik uygulanır.");
    }

    // Sürüm listesi (Mojang): arayüzü bekletmeden Job içinde çekilir.
    void fetch_versions() {
        if (job.busy() || versionsLoaded) return;
        auto out = std::make_shared<std::vector<McVersion>>();
        auto err = std::make_shared<std::string>();
        job.start("Sürüm listesi", [out, err](Job&) { return versions_fetch(*out, *err); },
                  [this, out, err](bool ok) {
                      versionsLoaded = ok;
                      versionsErr = ok ? "" : *err;
                      if (ok) versions = *out;
                      else add("Sürüm listesi alınamadı: " + *err);
                  });
    }

    std::vector<std::string> version_ids() const {
        std::vector<std::string> ids;
        for (const auto& v : versions)
            if (mc_is_release(v)) ids.push_back(v.id);
        return ids;
    }

    // Seçim değiştiyse kaydeder, mod sonucunu günlüğe yazar.
    void apply_prep(const ModPrep& r) {
        modPlan = r.plan;
        modsScanned = true;
        for (const auto& n : r.plan.notes) add(n);
        for (const auto& m : r.plan.mods)
            if (!m.problem.empty()) add("Mod eklenmedi: " + m.file + " (" + m.problem + ")");
        if (r.selMc != cfg.selMc || (!r.selMc.empty() && r.selLoader != cfg.selLoader)) {
            cfg.selMc = r.selMc;
            if (!r.selMc.empty()) cfg.selLoader = r.selLoader;
            config_save(cfg);
            add("Sürüm: " + (r.selMc.empty() ? std::string(kHomeMc) + " (HybridEngine)" : r.selMc + " (" + r.selLoader + ")"));
        }
    }

    // Modlar sayfası: yalnızca tarar ve planlar (indirme/kopyalama yok).
    void scan_mods_ui() {
        if (job.busy()) return;
        auto r = std::make_shared<ModPrep>();
        job.start("Mod klasörü taranıyor", [c = cfg, ids = version_ids(), r](Job& j) { return prepare_mods(c, ids, false, *r, j); },
                  [this, r](bool ok) {
                      if (!ok) return add("Mod taraması başarısız: " + r->err);
                      modPlan = r->plan;
                      modsScanned = true;
                  });
    }

    // OYNA: mod klasörü taranır, gerekirse sürüm seçilip kurulur, modlar eşitlenir; bitince oyun başlatılır.
    // Kilitli hesapta önce şifre sorulur (askUnlock); Microsoft belirteci gerekiyorsa hazırlık işinde yenilenir.
    // v4.0: legacy olmayan kategoride oyun klasörü hazırlanır, ortak görünüm dosyaları ve HybridEngine jar'ı eşitlenir.
    void prepare_category() {
        if (cfg.catLegacy) return;
        category_seed_game_dir(P(cfg.homeGameDir), P(cfg.gameDir));
        engine_share_look(P(cfg.homeGameDir), P(cfg.gameDir));
        const EngineSync s = engine_sync(cfg, user_dir());
        if (!s.err.empty()) return add(s.err + ". Kategori HybridEngine olmadan açılır.");
        if (s.copied) add("HybridEngine kategoriye kuruldu: " + U(user_dir()));
        if (!s.sha256.empty() && !approved().count(s.sha256)) {
            cfg.approvedMods.push_back(s.sha256);  // kendi derlediğin jar: VirusTotal sorusu sorulmaz
            config_save(cfg);
        }
    }

    void play() {
        if (job.busy()) return;
        if (!vtChecked && !vtAskOpen) prepare_category();
        const Account* cur = accs.active_account();
        if (!cur) return add("Başlatılamadı: hesap yok (Hesaplar sayfası)");
        if (cur->locked() && !is_unlocked(cur->id)) {
            askUnlock = true;
            return;
        }
        if (vtAskOpen) return;
        if (!vtChecked) return start_vt_check();
        vtChecked = false;  // bir sonraki OYNA yeniden doğrular (önbellekten; yalnızca yeni jar'lar sorulur)
        if (!held.empty()) add(std::to_string(held.size()) + " mod VirusTotal kararı beklediği için oyuna eklenmeyecek.");
        gfx_prepare_mods(*this);  // v5.0: VulkanMod / Sodium / Iris (mod eşitlemesinden önce)
        auto r = std::make_shared<ModPrep>();
        auto acc = std::make_shared<Account>(*cur);
        auto aerr = std::make_shared<std::string>();
        job.start(T("Hazırlanıyor"),
                  [c = cfg, ids = version_ids(), r, acc, aerr](Job& j) {
                      if (acc->type == AccType::Microsoft) {
                          j.stage("Microsoft oturumu denetleniyor");
                          if (!ms_refresh_if_needed(ms_client_id(c.msClientId), *acc, *aerr)) return r->err = *aerr, false;
                      }
                      return prepare_mods(c, ids, true, *r, j);
                  },
                  [this, r, acc](bool ok) {
                      if (Account* a = accs.find(acc->id); a && (a->mcToken != acc->mcToken || a->msRefresh != acc->msRefresh)) {
                          *a = *acc;  // yenilenen Microsoft belirteci
                          save_accounts();
                      }
                      if (!ok) return add("Başlatılamadı: " + r->err);
                      apply_prep(*r);
                      launch(r->target, account_auth(*acc, ms_client_id(cfg.msClientId)));
                  });
    }

    void launch(const LaunchTarget& t, const Auth& auth) {
        std::vector<std::string> argv;
        std::string err, warn;
        if (!build_command(cfg, t, auth, argv, err, warn)) {
            add("Başlatılamadı: " + err);
            return;
        }
        if (!warn.empty()) add(warn);
        if (!joinAddr.empty()) {  // v3.4 Katıl: 1.20+ quickPlay (PPL yalnızca 1.21.7+ kurar)
            argv.push_back("--quickPlayMultiplayer");
            argv.push_back(joinAddr);
            add("Doğrudan bağlanılacak: " + joinAddr);
            joinAddr.clear();
        }
        if (t.home && !enforce_pack()) return;
        if (skin.changed) look_save(*this);
        if (t.home || !cfg.catLegacy) write_hud_props(*this);  // HUD, analiz ve kısa komut seçimleri (page_hud.cpp)
        if (const std::string g = perf_apply_gpu_preference(cfg, argv.empty() ? "" : argv[0]); !g.empty()) add(g);  // v7.1
        gfx_on_launch(*this, t);  // v5.0: 26.4 grafik API ayarı (options.txt), çökme sonrası geri dönüş için rota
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
        if (host_os() == HostOs::Linux && eng.get("bg.gameMode", "false") == "true") {  // macOS: GameMode yok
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
        // v3.3 çökme doktoru: game_output.log'un bu çalışmaya ait kısmı başlatma anındaki boyuttan sonrası.
        std::error_code sec;
        const auto outSize = fs::file_size(data_file("game_output.log"), sec);
        const long long startAt = static_cast<long long>(std::time(nullptr));
        ProcHandle proc = 0;
        guard_stop(*this);  // v6.3: PPL Guard taraması oyundan önce kapanır
        const long pid = spawn_detached(argv, P(t.gameDir), data_file("game_output.log"), err, true, &proc);  // ABOVE_NORMAL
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
        if (t.home || !cfg.catLegacy) bench_watch_start(*this, t.gameDir);  // v4.0 kart tuşu / Ultra Benchmark sonucu
        watch_game(*this, proc, pid, t.gameDir, startAt, sec ? 0 : static_cast<long long>(outSize));
        if (onGameStart) onGameStart();
        // Oyun sert çökerse askıdaki süreçleri bekçi çözer (launcher kapansa da sürer).
        if (is_windows() && eng.get("bg.enabled", "true") != "false") {
            std::string werr;
            if (!bg_watch_spawn(pid, bg_state_path(), werr)) add("Oyun Modu bekçisi başlatılamadı: " + werr);
        }
        if (cfg.discordRpc) {  // v7.4
            const Category* k = category_active(cfg);
            const std::string mcv = cfg.selMc.empty() ? std::string(kHomeMc) : cfg.selMc;
            const std::string ld = t.home ? "HybridEngine" : cfg.selLoader == "vanilla" ? Ts("Saf") : cfg.selLoader;
            discord.set("Minecraft " + mcv + " | " + ld, k ? Ts("Kategori: ") + k->name : std::string(), startAt);
        }
        add("Oyun başlatıldı (PID " + std::to_string(pid) + ", " + auth.name + (auth.userType == "msa" ? " [Microsoft]" : "") +
            ", " + t.versionId + ", -Xmx" +
            std::to_string(cfg.xmxMb) + "M, " + std::to_string(cfg.gameWidth) + "x" + std::to_string(cfg.gameHeight) +
            ")");
    }
};

// Serbest aralıklar: mod tarafıyla aynı (RenderScale.MIN_SCALE/MAX_SCALE/MAX_BIAS, FrameGen.MIN_FACTOR/MAX_FACTOR).
constexpr int kScaleMin = 5, kScaleMax = 100, kFactorMin = 2, kFactorMax = 8;
constexpr float kBiasMax = 4.f;

int         parse_int(const std::string& s, int def);
float       parse_float(const std::string& s, float def);
std::string fmt2(float v);
void        commit_prop(App& a, Props& p, const fs::path& path, const std::string& key, const std::string& val);

void page_play(App& a);
void hero_card(App& a);     // v6.3 ui_hero.cpp: kategori vitrini, OYNA, Hızlı Sunucu Girişi
void side_panel(App& a);    // v6.3 ui_sidepanel.cpp: dönen 3B skin + donanım + son F9 benchmark
void category_bar(App& a);  // v4.0 ui_catbar.cpp: Ana Ekran kategori çubuğu
void category_switch(App& a, const std::string& id);
void quick_servers_card(App& a);  // v4.0 page_quick.cpp: favori sunucular (Direct Launch)
void quick_cmds_card(App& a);     // v4.0 page_quick.cpp: tek tuşlu sunucu komutları
void bench_poll(App& a);          // v4.0 page_analysis.cpp: her kare, oyun açıkken üretilen kartlar
void analysis_on_exit(App& a, const GameExit& e);  // oyun kapandı: son kartlar + analiz sonucu
void analysis_card(App& a);       // Performans sayfası: Mod FPS Analizi
void page_accounts(App& a);
void unlock_popup(App& a);  // OYNA'da kilitli hesap şifresi (her karede çağrılır)
void vt_popup(App& a);      // "Modrinth'te doğrulanmamış mod" sorusu (her karede çağrılır)
void held_mods_card(App& a);  // kararını bekleyen modlar (Oyna ve Modlar sayfası)
void page_mods(App& a);
// v3.3
void hud_card(App& a);         // Oyna sayfası: HUD Modülleri
void store_section(App& a);    // Modlar sayfası: Modrinth mağaza + güncelleyici
void store_poll(App& a);       // her kare: mağaza arama işi
void store_install_slug(App& a, const std::string& slug);  // çökme doktoru: eksik bağımlılığı kur
void crash_poll(App& a);       // her kare: biten oyun süreçleri -> çökme analizi
void crash_check_previous(App& a);  // açılış: launcher kapalıyken oluşan çökme raporu
void crash_popup(App& a);      // her kare: çökme doktoru penceresi
void disabled_by_ppl_card(App& a);  // Modlar sayfası: .disabled_by_ppl
// v7.7 Mod Avcısı (page_hunt.cpp)
void hunt_load(App& a);                        // açılış: yarım kalan av (launcher kapanmış olabilir)
bool hunt_possible(App& a);                    // mod klasöründe en az 2 jar var mı
void hunt_start(App& a);                       // avı başlat: tur 0 planla, jar'ları taşı, oyunu aç
void hunt_on_exit(App& a, bool crashed);       // oyun kapandı (av sürerken çökme doktoru yerine)
void hunt_stop(App& a, const std::string& disableJar = "");  // her jar'ı geri koy (+ isteğe bağlı suçluyu kapat)
void hunt_popups(App& a);                      // her kare: soru + sonuç pencereleri, sıradaki turu başlatma
void hunt_card(App& a, bool offerStart = false);  // Oyna + Modlar: av durumu (offerStart: av yokken başlatma kartı)
void page_perf(App& a);
void page_look(App& a);  // v3.5 Görünüm: Stüdyo + Editör
void page_settings(App& a);
void page_media(App& a);  // v7.4 page_media.cpp: Galeri ve Dünyalar
void media_reload(App& a);  // v7.7: dünya listesini yeniden oku (Dünya Devri sonrası)
// v7.7 Dünya Devri (page_handoff.cpp, handoff.h)
struct WorldInfo;
void handoff_send_world(App& a, const WorldInfo& w);  // PC -> telefon: zip + QR
void handoff_receive(App& a);                         // telefon -> PC: QR
void handoff_popup(App& a);                           // her kare
bool handoff_active(App& a);                          // aktarım sürerken döngü 4 Hz uyansın
void page_friends(App& a);
void friends_body(App& a);  // v6.3: page_friends'in başlıksız kartları (LAN ve Fair-Play sayfası)
// v7.8 PPL Röle: davet koduyla katıl (kodu doğrular, 127.0.0.1'de kapı açar, oyunu oraya bağlanacak şekilde başlatır).
void relay_join(App& a, const std::string& code);
std::string relay_url(const App& a);  // launcher.json relayUrl ya da varsayılan röle
void social_tick(App& a);
bool social_active(App& a);  // v3.6: arkadaş sunucusu/LAN paylaşımı çalışıyor: döngü en az 1 Hz uyanmalı
std::shared_ptr<FriendHub> social_hub(App& a);  // arkadaş sunucusu (adres/ad değişince yeniden kurulur); yalnızca social.q içinde kullan  // her karede: arkadaş sunucusu sonuçları, LAN paylaşım durumu, periyodik yoklama
void social_stop(App& a);
// v5.0 grafik arka ucu (gfx_apply.cpp)
void gfx_start_probe(App& a);                         // açılış: Vulkan yoklaması alt süreçte, arka planda
void gfx_on_exit(App& a, const GameExit& e);          // oyun kapandı: Vulkan açılış çökmesi -> OpenGL
void gfx_crash_buttons(App& a);                       // çökme doktoru: "OpenGL ile tekrar dene"
const char* gfx_route_label(const App& a);           // v6.3: vitrin rozeti (Vulkan / OpenGL)
void gfx_play_status(App& a);                         // Oyna sayfası: grafik motoru satırı
void gfx_profile_card(App& a);                        // v6.3 Performans: donanım profili önerisi + Uygula
void gfx_card(App& a);                                // Performans sayfası: Grafik Arka Ucu seçicisi
bool gfx_probe_ready(GfxProbe& out);                  // v5.1: açılış yoklaması bittiyse sonucu verir
// v5.1 görsel kimlik (ui_welcome.cpp)
void welcome_draw(App& a);       // her kare: ilk açılış karşılama sihirbazı (açıksa tam pencere)
void welcome_open(int step = 0); // Ayarlar'dan yeniden açma (ya da --welcome ekran görüntüsü)
void theme_card(App& a);         // Ayarlar > Genel: tema, vurgu rengi, hareketi azalt, sihirbaz
void theme_hint(App& a);         // Ana Ekran: v5.1 öncesi kullanıcıya bir kez "yeni görünüm" şeridi
const char* theme_name(int i);   // page_theme.cpp
const char* accent_name(int i);
void theme_choose(App& a, int theme);  // uygula + kaydet
bool theme_preview(const char* id, int theme, int accent, bool selected, ImVec2 size);
void accent_swatches(App& a);
// v6.3 PPL Guard (page_guard.cpp)
void page_guard(App& a);
void update_card(App& a);  // v6.5 page_update.cpp: Ayarlar > Genel
void update_hint(App& a);  // v6.5: hazır güncelleme şeridi (Oyna)
void guard_stop(App& a);                    // oyun başlarken: süren taramayı durdur (oyun sırasında 0 yük)
void guard_drop(App& a, const char* path);  // Güvenlik sayfası açıkken pencereye bırakılan yol
// v4.1 Katalog Pazarı
void page_market(App& a);                                // page_market.cpp
void packwiz_open(App& a, const std::string& catId);    // ui_packwiz.cpp: "Katalog için Paketle"
void packwiz_popup(App& a);                              // kategori çubuğu her karede çağırır
// v7.4 içe aktarma (ui_import.cpp)
void import_pick_file(App& a);                 // dosya seçici -> paket özeti
bool import_try_drop(App& a, const char* path); // pencereye bırakılan .mrpack/.zip (değilse false)
void import_open_migrate(App& a);              // başka launcher'lardan taşıma listesi
void import_popup(App& a);                     // her kare (kategori çubuğu çağırır)
void import_card(App& a);                      // Katalog Pazarı: İçe aktar kartı  // kapanışta: paylaşım eşlemesini sil, duyuruyu kaldır

} // namespace hl
