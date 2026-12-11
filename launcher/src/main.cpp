// main.cpp — Photon Pulse Launcher (PPL): GLFW + Dear ImGui (OpenGL 3.3). Sol menü: Oyna, Hesaplar, Modlar, Skin, Performans,
// Ayarlar.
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

#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_opengl3_loader.h"
#include "app.h"
#include "stb_image_write.h"

using namespace hl;
using namespace hl::ui;

namespace {

App* g_app = nullptr;

void on_drop(GLFWwindow*, int count, const char** paths) {
    if (!g_app || count < 1) return;
    std::snprintf(g_app->skin.pathBuf, sizeof(g_app->skin.pathBuf), "%s", paths[0]);
    std::string err;
    g_app->skin.status = g_app->skin.load_png(paths[0], err) ? std::string("Yüklendi: ") + paths[0] : err;
    g_app->look.status = g_app->skin.status;
    if (err.empty()) std::snprintf(g_app->look.label, sizeof(g_app->look.label), "%s", hl::U(hl::P(paths[0]).stem()).c_str());
}

bool g_animating = false;  // sayfa geçişi sürerken olay beklenmez (akıcı çizim)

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

constexpr int kPageCount = 7;
const char* page_name(int i) {
    switch (i) {
    case 0: return T("Oyna");
    case 1: return T("Hesaplar");
    case 2: return T("Modlar");
    case 3: return T("Arkadaşlar");
    case 4: return T("Görünüm");
    case 5: return T("Performans");
    default: return T("Ayarlar");
    }
}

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
    for (int i = 0; i < kPageCount; ++i)
        if (nav_item(page_name(i), page == i) && page != i) page = i, pageAt = glfwGetTime();
    ImGui::PopStyleVar();

    // Alt bilgi: oyuncu ve modpack durumu
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 26 - lh * 3);
    ImGui::Indent(6);
    ImGui::TextDisabled("%s", T("Oyuncu"));
    ImGui::TextUnformatted(a.cfg.username.c_str());
    if (const Account* acc = a.accs.active_account(); acc && acc->type != AccType::Offline) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", T(acc_type_label(acc->type)));
    }
    const PackStatus& st = a.pack;
    if (!st.hasManifest && st.err.empty()) ImGui::TextDisabled("%s", T("Modpack kilidi kurulu değil"));
    else if (st.clean()) ImGui::TextColored(kOk, "%s", T("Modpack doğrulandı"));
    else ImGui::TextColored(kWarn, "%s", T("Modpack onarım gerekiyor"));
    ImGui::Unindent(6);
    ImGui::EndChild();
    // Menü ile içerik arasında ince ayraç
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(mx.x - 1, mn.y), ImVec2(mx.x - 1, mx.y), ImGui::GetColorU32(kBorder));
}

void draw_frame(App& a, int& page, double& pageAt, bool instant) {
    social_tick(a);  // v3.4: arkadaş sunucusu sonuçları ve LAN paylaşım durumu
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
    case 1: page_accounts(a); break;
    case 2: page_mods(a); break;
    case 3: page_friends(a); break;
    case 4: page_look(a); break;
    case 5: page_perf(a); break;
    default: page_settings(a); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    unlock_popup(a);  // OYNA: kilitli hesap şifresi (hangi sayfada olursa olsun)
    vt_popup(a);      // OYNA: Modrinth'te doğrulanmamış mod sorusu
    crash_popup(a);   // v3.3: oyun çöktüyse çökme doktoru
    ImGui::End();
}

} // namespace

// Test modları: --dry-run (oyun komutunu launcher_dryrun.txt'ye yazar, başlatmaz),
// --shot <png> <sekme 0-5> (3 = Performans, 4 = Modlar, 5 = Hesaplar) (birkaç kare çizip ekran görüntüsünü kaydeder ve çıkar).
static int dry_run() {
    Config c;
    std::string err, warn;
    config_load(c, err);
    std::vector<std::string> argv;
    std::string out;
    if (!build_command(c, active_target(c), offline_auth(c.username), argv, err, warn)) out = "HATA: " + err + '\n';
    out += warn;
    for (const auto& a : argv) out += a + '\n';
    write_text(exe_dir() / "launcher_dryrun.txt", out);
    return argv.empty() ? 1 : 0;
}

// --install <sürüm> <fabric|quilt>: sürümü kurar (test); sonucu launcher_install.txt'ye yazar (0 = başarılı).
static int install_cli(const char* mc, const char* loader) {
    Config c;
    std::string err;
    config_load(c, err);
    err.clear();
    Job job;
    bool ok = false;
    job.start("install", [&](Job& j) { return ok = version_install(P(c.mcDir), mc, loader, j, err); });
    while (job.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::string out;
    job.poll([&](const std::string& l) { out += l + "\n"; });
    out += ok ? "OK " + profile_id(loader, mc) + "\n" : "HATA: " + err + "\n";
    write_text(exe_dir() / "launcher_install.txt", out);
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
    write_text(exe_dir() / "launcher_mods.txt", out);
    return ok ? 0 : 1;
}

// --translate <dil>: dil dosyasını (eksik metinleri) çevirir ve önbelleğe yazar; sonuç launcher_i18n.txt (0 = başarılı).
static int translate_cli(const char* lang) {
    Config c;
    std::string err;
    config_load(c, err);
    err.clear();
    std::map<std::string, std::string> table;
    const fs::path file = i18n_path(c.gameDir, lang);
    i18n_load(file, table);
    Job job;
    bool ok = false;
    job.start("i18n", [&](Job& j) { return ok = i18n_translate(lang, i18n_sources(), table, j, err); });
    while (job.busy()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    job.poll([](const std::string&) {});
    std::string out = ok ? "OK " + U(file) + "\n" : "HATA: " + err + "\n";
    if (ok && !i18n_save(file, table)) out = "HATA: yazilamadi " + U(file) + "\n", ok = false;
    for (const auto& [k, v] : table) out += k + " => " + v + "\n";
    write_text(exe_dir() / "launcher_i18n.txt", out);
    return ok ? 0 : 1;
}

// --pack-check <gameDir> / --pack-repair <gameDir>: kilit sonucunu launcher_pack.txt'ye yazar (0 = temiz).
static int pack_cli(const char* game, bool repair) {
    PackStatus st = modpack_verify(P(game));
    std::string out = "once: " + modpack_summary(st) + "\n", err;
    for (const auto& b : st.bad) out += "  " + b + "\n";
    if (repair && !st.clean())
        out += modpack_repair(P(game), st, err) ? "onarildi: " + modpack_summary(st) + "\n" : "HATA: " + err + "\n";
    write_text(exe_dir() / "launcher_pack.txt", out);
    return st.clean() ? 0 : 1;
}

int main(int argc, char** argv) {
    const char* shot = nullptr;
    const char* langArg = nullptr;
    int shotTab = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dry-run") == 0) return dry_run();
        if (std::strcmp(argv[i], "--watch") == 0) return bg_watch_main();
        if (std::strcmp(argv[i], "--install") == 0 && i + 2 < argc) return install_cli(argv[i + 1], argv[i + 2]);
        if (std::strcmp(argv[i], "--translate") == 0 && i + 1 < argc) return translate_cli(argv[i + 1]);
        if (std::strcmp(argv[i], "--lang") == 0 && i + 1 < argc) langArg = argv[i + 1];  // --shot ile: önbellekten dil
        if (std::strcmp(argv[i], "--scan-mods") == 0) return mods_cli(false);
        if (std::strcmp(argv[i], "--prep-mods") == 0) return mods_cli(true);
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
    app.load_accounts();
    app.load_held();
    app.watch.wake = [] { glfwPostEmptyEvent(); };  // oyun kapanınca çökme doktoru beklemeden çalışsın
    crash_check_previous(app);  // launcher kapalıyken oluşan çökme raporu
    const std::string lang = langArg ? langArg : app.cfg.language;
    if (lang != "tr") {  // yalnızca önbellek: açılışta ağ kullanılmaz
        std::map<std::string, std::string> table;
        if (i18n_load(i18n_path(app.cfg.gameDir, lang), table)) {
            if (langArg) i18n_set(lang, std::move(table));  // test görüntüsü: launcher.json'a yazılmaz
            else app.apply_language(lang, std::move(table));
        } else {
            app.add("Dil dosyası yok (" + lang + "): Ayarlar > Dil ile yeniden seç.");
        }
    }

    // --shot sekme numaraları eski sırayla: 0 Oyna, 1 Skin, 2 Ayarlar, 3 Performans, 4 Modlar, 5 Hesaplar, 6 Arkadaşlar
    static const int kShotPage[] = {0, 4, 6, 5, 2, 1, 3};
    int frame = 0, page = 0;
    double pageAt = -1.0;
    while (!glfwWindowShouldClose(win)) {
        glfwWaitEventsTimeout(shot || g_animating ? 0.0 : 0.05);  // boşta CPU yakmasın; geçişte akıcı
        app.job.poll([](const std::string& line) { g_app->add(line); });
        store_poll(app);
        crash_poll(app);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (shot && frame < 2) page = kShotPage[std::clamp(shotTab, 0, 6)];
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
    social_stop(app);  // LAN paylaşımı: modemdeki port eşlemesini sil
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}