// main.cpp — Photon Pulse Launcher (PPL): GLFW + Dear ImGui (OpenGL 3.3): pencere, olay döngüsü ve test komutları.
// Çerçeve ve sol menü ui_shell.cpp'de (Ana Ekran, Modlar, Görünüm, Ayarlar > Genel / Hesaplar / Performans).
// Ayarlar exe yanındaki launcher.json'da (mod kurulumda yazar). Skin: <gameDir>/hybridengine/skin.png + skin_model.txt.
// Performans: <gameDir>/hybridengine/render.properties (6.4) + kilitli modpack (oyun başlamadan doğrulanır/onarılır).
#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "natives.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h"
#include "app.h"
#include "gfx_probe.h"
#include "ui_fx.h"
#include "ui_shell.h"
#include "stb_image_write.h"

using namespace hl;
using namespace hl::ui;

namespace {

App* g_app = nullptr;

void on_drop(GLFWwindow*, int count, const char** paths) {
    if (!g_app || count < 1) return;
    if (g_app->guard.visible) return guard_drop(*g_app, paths[0]);  // v6.3: Güvenlik sekmesi tarama hedefi
    if (import_try_drop(*g_app, paths[0])) return;                  // v7.4: .mrpack / CurseForge .zip -> İçe aktar
    std::snprintf(g_app->skin.pathBuf, sizeof(g_app->skin.pathBuf), "%s", paths[0]);
    std::string err;
    g_app->skin.status = g_app->skin.load_png(paths[0], err) ? std::string("Yüklendi: ") + paths[0] : err;
    g_app->look.status = g_app->skin.status;
    if (err.empty()) std::snprintf(g_app->look.label, sizeof(g_app->look.label), "%s", hl::U(hl::P(paths[0]).stem()).c_str());
}

} // namespace

// Test modları: --dry-run (oyun komutunu launcher_dryrun.txt'ye yazar, başlatmaz), --update-check / --update-apply (v6.5),
// --shot <png> <sekme 0-7> [--accent aurora|sage|photon|emerald|ruby|violet] [--theme carbon|obsidian] [--welcome 0-2] (1 = Görünüm, 4 = Modlar, 6 = Arkadaşlar, 7 = Katalog Pazarı) (birkaç kare çizip ekran görüntüsünü kaydeder ve çıkar).
static int dry_run() {
    Config c;
    std::string err, warn;
    config_load(c, err);
    std::vector<std::string> argv;
    std::string out;
    if (!build_command(c, active_target(c), offline_auth(c.username), argv, err, warn)) out = "HATA: " + err + '\n';
    out += warn;
    for (const auto& a : argv) out += a + '\n';
    write_text(data_file("launcher_dryrun.txt"), redact_secrets(out));  // v6.2: --accessToken maskelenir
    return argv.empty() ? 1 : 0;
}

// --install <sürüm> <fabric|quilt|vanilla>: sürümü kurar (test); sonucu launcher_install.txt'ye yazar (0 = başarılı).
static int install_cli(const char* mc, const char* loader) {
    Config c;
    std::string err;
    config_load(c, err);
    err.clear();
    Job job;
    bool ok = false;
    int natives = 0;
    job.start("install", [&](Job& j) {
        return ok = version_install(P(c.mcDir), mc, loader, j, err, P(c.mcDir) / "versions" / profile_id(loader, mc)) &&
                    natives_extract(P(c.mcDir), mc, profile_id(loader, mc), natives, err);
    });
    while (job.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::string out;
    job.poll([&](const std::string& l) { out += l + "\n"; });
    out += ok ? "OK " + profile_id(loader, mc) + " natives=" + std::to_string(natives) + "\n" : "HATA: " + err + "\n";
    write_text(data_file("launcher_install.txt"), out);
    return ok ? 0 : 1;
}

// --scan-mods / --prep-mods: mod klasörünü tarar (prep: sürüm kurar, bağımlılık indirir, eşitler); launcher_mods.txt.
static int mods_cli(bool apply) {
    Config c;
    std::string err;
    config_load(c, err);
    Job job;
    ModPrep r;
    bool ok = false;
    job.start("mods", [&](Job& j) { return ok = prepare_mods(c, {}, apply, r, j); });
    while (job.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::string out;
    job.poll([&](const std::string& l) { out += l + "\n"; });
    out += "hedef: " + r.plan.mc + " " + r.plan.loader + " -> " + r.target.versionId + " (" + r.target.gameDir + ")\n";
    for (const auto& n : r.plan.notes) out += "not: " + n + "\n";
    for (const auto& m : r.plan.mods)
        out += m.file + " | " + m.id + " " + m.version + " | " + m.loader + " | provides " + std::to_string(m.provides.size()) +
               " | " + (m.problem.empty() ? "UYUMLU" : m.problem) + "\n";
    out += ok ? "OK\n" : "HATA: " + r.err + "\n";
    write_text(data_file("launcher_mods.txt"), out);
    return ok ? 0 : 1;
}

// --translate <dil>: dil dosyasını (eksik metinleri) çevirir ve önbelleğe yazar; sonuç launcher_i18n.txt (0 = başarılı).
static int translate_cli(const char* lang) {
    Config c;
    std::string err;
    config_load(c, err);
    err.clear();
    std::map<std::string, std::string> table;
    const fs::path file = i18n_path(c.homeGameDir, lang);
    i18n_load(file, table);
    Job job;
    bool ok = false;
    job.start("i18n", [&](Job& j) { return ok = i18n_translate(lang, i18n_sources(), table, j, err); });
    while (job.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    job.poll([](const std::string&) {});
    std::string out = ok ? "OK " + U(file) + "\n" : "HATA: " + err + "\n";
    if (ok && !i18n_save(file, table)) out = "HATA: yazilamadi " + U(file) + "\n", ok = false;
    for (const auto& [k, v] : table) out += k + " => " + v + "\n";
    write_text(data_file("launcher_i18n.txt"), out);
    return ok ? 0 : 1;
}

// --pack-check <gameDir> / --pack-repair <gameDir>: kilit sonucunu launcher_pack.txt'ye yazar (0 = temiz).
static int pack_cli(const char* game, bool repair) {
    PackStatus st = modpack_verify(P(game));
    std::string out = "once: " + modpack_summary(st) + "\n", err;
    for (const auto& b : st.bad) out += "  " + b + "\n";
    if (repair && !st.clean())
        out += modpack_repair(P(game), st, err) ? "onarildi: " + modpack_summary(st) + "\n" : "HATA: " + err + "\n";
    write_text(data_file("launcher_pack.txt"), out);
    return st.clean() ? 0 : 1;
}

int main(int argc, char** argv) {
    const char* shot = nullptr;
    const char* langArg = nullptr;
    const char* accentArg = nullptr;
    const char* themeArg = nullptr;  // --shot: carbon | obsidian
    int welcomeArg = -1;             // v5.1 --shot: karşılama sihirbazı adımı (0-2)
    const char* analysisArg = nullptr;  // v5.1 --shot: örnek analysis/last.json (kare süresi grafiği)
    const char* musicDemoArg = nullptr;  // v7.3 --shot: klasördeki ilk parça çalarken (mini bar + Yerel Müzik)
    bool handoffDemo = false;  // v7.7 --shot: Dünya Devri penceresi (Telefondan al, gerçek QR)
    const char* spotifyDemoArg = nullptr;  // v7.6 --shot: setup | connected (Spotify Connect kartı, örnek durum)
    int winW = 1280, winH = 800, resizeW = 0, resizeH = 0;  // --size WxH (ekran görüntüsü testleri: büyük/tam ekran pencere)
    int shotTab = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dry-run") == 0) return dry_run();
        if (std::strcmp(argv[i], "--update-check") == 0) return hl::upd_cli_check();  // v6.5
        if (std::strcmp(argv[i], "--update-apply") == 0) {  // v6.5: hazır güncellemeyi kurar, başlatmaz
            const bool ok = hl::upd_apply_at_start(argc, argv, false);
            std::printf("%s\n", ok ? "guncelleme kuruldu" : "kurulacak guncelleme yok ya da kurulamadi (update.log)");
            return ok ? 0 : 1;
        }
        if (std::strcmp(argv[i], "--gfx-probe") == 0 && i + 1 < argc) return hl::gfx_probe_child(hl::P(argv[i + 1]));  // v5.0
        if (std::strcmp(argv[i], "--watch") == 0) return bg_watch_main();
        if (std::strcmp(argv[i], "--install") == 0 && i + 2 < argc) return install_cli(argv[i + 1], argv[i + 2]);
        if (std::strcmp(argv[i], "--translate") == 0 && i + 1 < argc) return translate_cli(argv[i + 1]);
        if (std::strcmp(argv[i], "--lang") == 0 && i + 1 < argc) langArg = argv[i + 1];  // --shot ile: önbellekten dil
        if (std::strcmp(argv[i], "--scan-mods") == 0) return mods_cli(false);
        if (std::strcmp(argv[i], "--prep-mods") == 0) return mods_cli(true);
        if (std::strcmp(argv[i], "--pack-check") == 0 && i + 1 < argc) return pack_cli(argv[i + 1], false);
        if (std::strcmp(argv[i], "--pack-repair") == 0 && i + 1 < argc) return pack_cli(argv[i + 1], true);
        if (std::strcmp(argv[i], "--shot") == 0 && i + 2 < argc) shot = argv[i + 1], shotTab = std::atoi(argv[i + 2]);
        if (std::strcmp(argv[i], "--accent") == 0 && i + 1 < argc) accentArg = argv[i + 1];  // --shot ile: vurgu rengi
        if (std::strcmp(argv[i], "--theme") == 0 && i + 1 < argc) themeArg = argv[i + 1];    // --shot ile: tema
        if (std::strcmp(argv[i], "--welcome") == 0 && i + 1 < argc) welcomeArg = std::atoi(argv[i + 1]);
        if (std::strcmp(argv[i], "--analysis") == 0 && i + 1 < argc) analysisArg = argv[i + 1];
        if (std::strcmp(argv[i], "--music-demo") == 0 && i + 1 < argc) musicDemoArg = argv[i + 1];  // --shot ile
        if (std::strcmp(argv[i], "--handoff-demo") == 0) handoffDemo = true;  // --shot ile
        if (std::strcmp(argv[i], "--spotify-demo") == 0 && i + 1 < argc) spotifyDemoArg = argv[i + 1];  // --shot ile
        if (std::strcmp(argv[i], "--size") == 0 && i + 1 < argc) std::sscanf(argv[i + 1], "%dx%d", &winW, &winH);  // --shot ile
        if (std::strcmp(argv[i], "--resize") == 0 && i + 1 < argc) std::sscanf(argv[i + 1], "%dx%d", &resizeW, &resizeH);  // --shot: 4. karede pencere boyutu değişir
    }
    // v6.5: hazırlanmış güncelleme varsa pencere açılmadan kurulur ve yeni sürüm başlatılır.
    if (!shot && hl::upd_apply_at_start(argc, argv)) return 0;
    const char* updatedTo = nullptr;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--updated") == 0) updatedTo = argv[i + 1];
    hl::migrate_generated_files();  // v6.1: eski sürümlerin exe yanına bıraktığı günlükler veri klasörüne
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);  // macOS: Core profil yalnızca forward-compat ile açılır
#ifdef __APPLE__
    glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_TRUE);  // v7.0 Retina: tam çözünürlüklü framebuffer
#endif
    GLFWwindow* win = glfwCreateWindow(winW, winH, (std::string(hl::kLauncherName) + " " + hl::kLauncherVersion).c_str(), nullptr, nullptr);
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
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // v5.1: Tab/ok tuşlarıyla gezinme + odak halkası
    style();
#ifdef __APPLE__
    {   // v7.0 Retina: pencere noktası başına piksel (2.0) kadar yoğun glif atlası; ImGui düzeni nokta biriminde kalır.
        int fw = 0, fh = 0, ww = 0, wh = 0;
        glfwGetFramebufferSize(win, &fw, &fh);
        glfwGetWindowSize(win, &ww, &wh);
        if (ww > 0 && fw > ww) g_fontDensity = static_cast<float>(fw) / static_cast<float>(ww);
    }
#endif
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
    app.load_accounts();
    app.load_held();
    app.watch.wake = [] { glfwPostEmptyEvent(); };
    app.wakeFn = [] { glfwPostEmptyEvent(); };  // v4.0 kart izleyicisi  // oyun kapanınca döngü uyansın (çökme doktoru + çizimi sürdür)
    if (updatedTo) app.add(std::string("Güncellendi: ") + hl::kLauncherName + " v" + updatedTo + " kuruldu.");
    if (shot) app.upd.load_state();
    else app.upd.start(app.cfg.autoUpdate, [] { return g_app->watch.running() > 0; }, [] { glfwPostEmptyEvent(); });
    crash_check_previous(app);  // launcher kapalıyken oluşan çökme raporu
    hunt_load(app);             // v7.7: yarım kalan Mod Avcısı
    if (app.cfg.discordRpc) app.discord.start(app.discord_id()), app.discord_idle();  // v7.4 (Discord yoksa sessiz)
    gfx_start_probe(app);  // v5.0: Vulkan yoklaması (alt süreç, arka planda)
    const std::string lang = langArg ? langArg : app.cfg.language;
    if (lang != "tr") {  // yalnızca önbellek: açılışta ağ kullanılmaz
        std::map<std::string, std::string> table;
        if (i18n_load(i18n_path(app.cfg.homeGameDir, lang), table)) {
            if (langArg) i18n_set(lang, std::move(table));  // test görüntüsü: launcher.json'a yazılmaz
            else app.apply_language(lang, std::move(table));
        } else {
            app.add("Dil dosyası yok (" + lang + "): Ayarlar > Dil ile yeniden seç.");
        }
    }

    set_reduce_motion(app.cfg.reduceMotion);
    theme_apply(themeArg ? themeArg : app.cfg.theme.c_str(), accentArg ? accentArg : app.cfg.accent.c_str(), false);
    if (shot) {  // ekran görüntüsü: sihirbaz yalnızca --welcome ile (launcher.json'a yazılmaz)
        if (welcomeArg >= 0) welcome_open(welcomeArg);
        else app.cfg.onboarded = true;
        std::string text, err;
        if (analysisArg && read_text(P(analysisArg), text) && !bench_parse(text, app.analysis, err)) app.add("analiz: " + err);
        if (musicDemoArg) music_demo(app, P(musicDemoArg));
        if (spotifyDemoArg) spotify_demo(app, spotifyDemoArg);
        if (handoffDemo) handoff_receive(app);
    }

    // v3.6 oyun içi sıfır etki: oyun başlayınca pencere simge durumuna küçülür (isteğe bağlı) ve döngü tamamen uyur.
    // Oyun kapanınca izleyici iş parçacığı boş bir olayla döngüyü uyandırır.
    static GLFWwindow* s_win = win;
    static bool s_minimizedByUs = false;
    app.onGameStart = [] {
        if (g_app->cfg.minimizeOnPlay) glfwIconifyWindow(s_win), s_minimizedByUs = true;
    };

    Shell shell;
    if (shot) shell_select_shot(shell, shotTab);
    int frame = 0, settle = 3;
    while (!glfwWindowShouldClose(win)) {
        const bool gameUp = app.watch.running() > 0;
        const bool hidden = glfwGetWindowAttrib(win, GLFW_ICONIFIED) || !glfwGetWindowAttrib(win, GLFW_VISIBLE);
        fx::set_paused(gameUp || hidden);
        fx::set_focused(glfwGetWindowAttrib(win, GLFW_FOCUSED) != 0);
        if (shot) {
            glfwPollEvents();
        } else if (settle > 0) {  // bir olaydan sonra ImGui'nin hover/düzen durumu oturana kadar birkaç kare
            --settle;
            glfwPollEvents();
        } else {
            double wait = fx::animating() ? 0.0 : fx::wake_in();
            if (app.job.busy() || app.store.job.busy()) wait = std::min(wait, 0.25);  // iş günlüğü/ilerleme
            if (social_active(app)) wait = std::min(wait, 1.0);
            if (handoff_active(app)) wait = std::min(wait, 0.25);  // v7.7 Dünya Devri: aktarım ilerlemesi
            if (music_active(app)) wait = std::min(wait, 0.5);  // v7.3: ilerleme, sonraki parça, oyun köprüsü  // arkadaş yoklaması / LAN duyurusu (çizimsiz de çalışır)
            if (!gameUp && ImGui::GetIO().WantTextInput) wait = std::min(wait, 0.53);  // yazı imleci yanıp söner
            if (wait <= 0) glfwPollEvents();
            else if (wait > 1e6) glfwWaitEvents();  // olay gelene kadar uyku: CPU/GPU 0
            else glfwWaitEventsTimeout(wait);
            if (wait > 0) settle = 2;
        }
        app.job.poll([](const std::string& line) { g_app->add(line); });
        store_poll(app);
        music_tick(app);   // v7.3 Müzik Merkezi (oyun açıkken de, çizim olmadan)
        social_tick(app);  // v3.4: arkadaş sunucusu sonuçları ve LAN paylaşımı (oyun açıkken de, çizim olmadan)
        crash_poll(app);
        bench_poll(app);  // v4.0: oyun açıkken kaydedilen benchmark kartları (günlüğe)  // biten oyun: "Oyun kapandı." + gerekiyorsa çökme doktoru
        if (s_minimizedByUs && app.watch.running() == 0) {
            glfwRestoreWindow(win), s_minimizedByUs = false;  // oyun kapandı: launcher geri gelir
            settle = 3;
        }
        if (glfwGetWindowAttrib(win, GLFW_ICONIFIED)) continue;  // simge durumunda hiç çizilmez
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (is_macos()) {
            // v7.0 Cmd kısayolları (ConfigMacOSXBehaviors açıkken KeyCtrl = Cmd). Cmd+Q GLFW menüsünden gelir.
            const ImGuiIO& io = ImGui::GetIO();
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_W, false)) glfwSetWindowShouldClose(win, GLFW_TRUE);
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Comma, false)) shell_select_shot(shell, 2);  // Ayarlar
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) glfwIconifyWindow(win);
        }
        fx::begin_frame();
        shell_draw(app, shell, shot != nullptr);
        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(win, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(kBg.x, kBg.y, kBg.z, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shot && resizeW > 0 && frame == 3) glfwSetWindowSize(win, resizeW, resizeH);
        if (shot && ++frame == (resizeW > 0 ? 16 : 8)) {
            std::vector<unsigned char> img(static_cast<std::size_t>(w) * h * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, img.data());
            stbi_flip_vertically_on_write(1);
            stbi_write_png(shot, w, h, 4, img.data(), w * 4);
            break;
        }
        glfwSwapBuffers(win);
    }
    app.upd.stop();
    music_stop(app);   // v7.3: ses aygıtı ve köprü kapanır
    social_stop(app);  // LAN paylaşımı: modemdeki port eşlemesini sil
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}