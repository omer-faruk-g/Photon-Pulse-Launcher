// page_media.cpp — v7.4 "Galeri ve Dünyalar": ekran görüntüsü galerisi + dünya (save) yöneticisi.
// Dosyalar etkin kategorinin oyun klasöründen okunur. Küçük resimler arka planda çözülür (256 px), GPU'ya yalnızca
// görünen kartlar için yüklenir. Oyun açıkken sayfa hiçbir dosya okumaz (0 FPS etkisi).
#include <atomic>
#include <map>
#include <mutex>
#include <thread>

#include "app.h"
#include "imgui_impl_opengl3_loader.h"
#include "stb_image.h"
#include "ui_fx.h"
#include "ui_icons.h"
#include "worlds.h"

namespace hl {
using namespace hl::ui;
namespace {

constexpr int kThumbW = 256;

struct Thumb {
    GLuint tex = 0;
    int    w = 0, h = 0;
    bool   failed = false;
};

struct MediaUi {
    int  tab = 0;  // 0 ekran görüntüleri, 1 dünyalar
    bool allCats = false;
    std::vector<Shot> shots;
    std::vector<WorldInfo> worlds;
    std::vector<fs::path> backups;
    std::string loadedFor;     // "oyunklasörü|tümü"
    double loadedAt = -100;
    std::map<std::string, Thumb> thumbs;
    // Arka plan çözücü: istenen yol -> RGBA piksel
    std::mutex m;
    std::vector<std::string> want;
    std::map<std::string, std::pair<std::vector<unsigned char>, std::pair<int, int>>> ready;
    std::thread worker;
    std::atomic<bool> busy{false};
    std::string viewer;  // büyük görünüm
    std::string trashAsk;
    ~MediaUi() {
        if (worker.joinable()) worker.join();  // çözücü bitmeden çıkışta std::terminate olmasın
    }
};
MediaUi g_md;

void decode_some() {
    for (;;) {
        std::string path;
        {
            std::lock_guard<std::mutex> g(g_md.m);
            if (g_md.want.empty()) return void(g_md.busy = false);
            path = g_md.want.back();
            g_md.want.pop_back();
        }
        int w = 0, h = 0, n = 0;
        std::vector<unsigned char> out;
        std::string data;
        if (read_text(P(path), data) && data.size() < (64u << 20)) {
            unsigned char* px = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(data.data()), static_cast<int>(data.size()), &w, &h, &n, 4);
            if (px && w > 0 && h > 0) {
                const int tw = std::min(kThumbW, w), th = std::max(1, h * tw / w);
                out.resize(static_cast<std::size_t>(tw) * th * 4);
                for (int y = 0; y < th; ++y)  // en yakın komşu küçültme (kutu ortalaması gerekmez: küçük resim)
                    for (int x = 0; x < tw; ++x) {
                        const unsigned char* s = px + (static_cast<std::size_t>(y * h / th) * w + x * w / tw) * 4;
                        std::copy(s, s + 4, &out[(static_cast<std::size_t>(y) * tw + x) * 4]);
                    }
                w = tw, h = th;
            }
            if (px) stbi_image_free(px);
        }
        std::lock_guard<std::mutex> g(g_md.m);
        g_md.ready[path] = {std::move(out), {w, h}};
    }
}

const Thumb* thumb(const std::string& path) {
    auto it = g_md.thumbs.find(path);
    if (it != g_md.thumbs.end()) return &it->second;
    {
        std::lock_guard<std::mutex> g(g_md.m);
        auto r = g_md.ready.find(path);
        if (r != g_md.ready.end()) {
            Thumb t;
            if (r->second.first.empty()) t.failed = true;
            else {
                t.w = r->second.second.first, t.h = r->second.second.second;
                glGenTextures(1, &t.tex);
                glBindTexture(GL_TEXTURE_2D, t.tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, r->second.first.data());
            }
            g_md.ready.erase(r);
            return &(g_md.thumbs[path] = t);
        }
        if (std::find(g_md.want.begin(), g_md.want.end(), path) == g_md.want.end()) g_md.want.push_back(path);
    }
    if (!g_md.busy) {
        if (g_md.worker.joinable()) g_md.worker.join();
        g_md.busy = true;
        g_md.worker = std::thread(decode_some);
    }
    return nullptr;
}

std::vector<fs::path> game_dirs(const App& a) {
    std::vector<fs::path> v = {P(active_target(a.cfg).gameDir)};
    if (g_md.allCats) {
        v.push_back(P(a.cfg.homeGameDir));
        for (const auto& k : a.cfg.categories)
            if (!k.legacy) v.push_back(category_root(a.cfg, k.id) / "game");
    }
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

void reload(App& a, bool force) {
    const std::string key = active_target(a.cfg).gameDir + "|" + (g_md.allCats ? "1" : "0") + "|" + std::to_string(g_md.tab);
    if (!force && key == g_md.loadedFor && ImGui::GetTime() - g_md.loadedAt < 10) return;
    g_md.loadedFor = key, g_md.loadedAt = ImGui::GetTime();
    if (g_md.tab == 0) g_md.shots = screenshots_list(game_dirs(a));
    else g_md.worlds = worlds_list(P(active_target(a.cfg).gameDir)), g_md.backups = world_backups(P(a.cfg.mcDir) / "photonpulse" / "backups");
}

std::string human(long long b) {
    char s[32];
    if (b >= (1ll << 30)) std::snprintf(s, sizeof(s), "%.1f GB", static_cast<double>(b) / (1 << 30));
    else if (b >= (1 << 20)) std::snprintf(s, sizeof(s), "%.1f MB", static_cast<double>(b) / (1 << 20));
    else std::snprintf(s, sizeof(s), "%lld KB", b / 1024);
    return s;
}

const char* mode_name(int m) {
    switch (m) {
    case 1: return T("Yaratıcı");
    case 2: return T("Macera");
    case 3: return T("İzleyici");
    default: return T("Hayatta Kalma");
    }
}

void gallery(App& a) {
    if (ImGui::Checkbox(T("Tüm kategoriler"), &g_md.allCats)) reload(a, true);
    ImGui::SameLine();
    if (ImGui::Button(T("Klasörü aç##ss"))) {
        const fs::path d = P(active_target(a.cfg).gameDir) / "screenshots";
        std::error_code ec;
        fs::create_directories(d, ec);
        open_folder(d);
    }
    ImGui::SameLine();
    ImGui::TextDisabled(T("%d ekran görüntüsü (oyunda F2)"), static_cast<int>(g_md.shots.size()));
    if (g_md.shots.empty()) return muted_wrapped(T("Henüz ekran görüntüsü yok. Oyunda F2'ye bas, burada görünür."));
    const float cell = 232.f, gap = 12.f;
    const int cols = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + gap) / (cell + gap)));
    const int rows = (static_cast<int>(g_md.shots.size()) + cols - 1) / cols;
    ImGuiListClipper clip;
    clip.Begin(rows, cell * 0.5625f + 34 + gap);
    while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
            for (int c = 0; c < cols; ++c) {
                const int i = r * cols + c;
                if (i >= static_cast<int>(g_md.shots.size())) break;
                const Shot& s = g_md.shots[static_cast<std::size_t>(i)];
                if (c) ImGui::SameLine(0, gap);
                ImGui::BeginGroup();
                ImGui::PushID(i);
                const ImVec2 p = ImGui::GetCursorScreenPos(), sz(cell, cell * 0.5625f);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::GetColorU32(kCard), 8.f);
                const Thumb* t = thumb(U(s.path));
                if (t && t->tex) {
                    // Kırpmadan sığdır (16:9 kutu)
                    const float k = std::min(sz.x / t->w, sz.y / t->h), w = t->w * k, h = t->h * k;
                    const ImVec2 o(p.x + (sz.x - w) * 0.5f, p.y + (sz.y - h) * 0.5f);
                    dl->AddImageRounded(static_cast<ImTextureID>(t->tex), o, ImVec2(o.x + w, o.y + h), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6.f);
                } else {
                    dl->AddText(ImVec2(p.x + 12, p.y + 12), ImGui::GetColorU32(kMuted), t && t->failed ? T("açılamadı") : "...");
                }
                if (ImGui::InvisibleButton("##ss", sz)) g_md.viewer = U(s.path);
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::TextDisabled("%s", U(s.path.filename()).c_str());
                ImGui::PopID();
                ImGui::EndGroup();
            }
        }
    // Büyük görünüm
    if (!g_md.viewer.empty()) ImGui::OpenPopup("##ssview");
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x * 0.8f, 0));
    if (ImGui::BeginPopupModal("##ssview", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) {
        const Thumb* t = thumb(g_md.viewer);
        if (t && t->tex) {
            const float w = ImGui::GetContentRegionAvail().x;
            ImGui::Image(static_cast<ImTextureID>(t->tex), ImVec2(w, w * t->h / std::max(1, t->w)));
        }
        ImGui::TextDisabled("%s", g_md.viewer.c_str());
        if (ImGui::Button(T("Klasörde göster"), ImVec2(180, 0))) reveal_file(P(g_md.viewer));
        ImGui::SameLine();
        if (ImGui::Button(T("Yolu kopyala"), ImVec2(150, 0))) ImGui::SetClipboardText(g_md.viewer.c_str());
        ImGui::SameLine();
        if (ImGui::Button(T("Kapat##ssv"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) g_md.viewer.clear(), ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void worlds(App& a) {
    const fs::path gd = P(active_target(a.cfg).gameDir), backups = P(a.cfg.mcDir) / "photonpulse" / "backups";
    if (ImGui::Button(T("Klasörü aç##saves"))) {
        std::error_code ec;
        fs::create_directories(gd / "saves", ec);
        open_folder(gd / "saves");
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Yenile##saves"))) reload(a, true);
    ImGui::SameLine();
    // v7.7 Dünya Devri: telefondaki PPL'den bu kategoriye dünya al (QR).
    ImGui::BeginDisabled(a.job.busy());
    if (ImGui::Button(T("Telefondan al"))) handoff_receive(a);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Telefonda oynadığın dünyayı aynı Wi-Fi üzerinden bu bilgisayara al. Aynı dünya burada da varsa eski hâli önce yedeklenir."));
    ImGui::SameLine();
    ImGui::TextDisabled(T("%d dünya"), static_cast<int>(g_md.worlds.size()));
    if (g_md.worlds.empty()) muted_wrapped(T("Bu kategoride dünya yok. Oyunda yeni bir dünya oluşturunca burada görünür."));
    std::vector<std::string> catNames;
    std::vector<std::string> catIds;
    for (const auto& k : a.cfg.categories)
        if (k.id != a.cfg.activeCategory && !k.legacy) catNames.push_back(k.name), catIds.push_back(k.id);
    for (std::size_t i = 0; i < g_md.worlds.size(); ++i) {
        const WorldInfo& w = g_md.worlds[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Separator();
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(w.name.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        char when[64] = "-";
        if (w.lastPlayed > 0) {
            const std::time_t t = static_cast<std::time_t>(w.lastPlayed / 1000);
            std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M", std::localtime(&t));
        }
        ImGui::TextDisabled("%s%s  |  %s  |  %s  |  %s", mode_name(w.gameType), w.hardcore ? " (Hardcore)" : "", w.version.empty() ? "?" : w.version.c_str(),
                            when, human(w.bytes).c_str());
        ImGui::BeginDisabled(a.job.busy());
        if (ImGui::SmallButton(T("Klasör"))) open_folder(w.dir);
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Yedekle"))) {
            auto out = std::make_shared<fs::path>();
            auto err = std::make_shared<std::string>();
            const Category* k = category_active(a.cfg);
            a.job.start(T("Dünya yedekleniyor"),
                        [w, backups, out, err, pre = k ? k->name : std::string("ppl")](Job&) { return world_backup(w, backups, pre, *out, *err); },
                        [&a, out, err, name = w.name](bool ok) {
                            a.add(ok ? "Dünya yedeklendi: " + name + " -> " + U(*out) : "Yedeklenemedi: " + *err);
                            reload(a, true);
                        });
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Telefona gönder"))) handoff_send_world(a, w);  // v7.7 Dünya Devri
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Bu dünyayı aynı Wi-Fi üzerinden telefondaki PPL'e gönder, orada kaldığın yerden devam et."));
        if (!catNames.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton(T("Kategoriye kopyala"))) ImGui::OpenPopup("##kopya");
            if (ImGui::BeginPopup("##kopya")) {
                for (std::size_t c = 0; c < catNames.size(); ++c)
                    if (ImGui::MenuItem(catNames[c].c_str())) {
                        std::string folder, err;
                        const fs::path to = category_root(a.cfg, catIds[c]) / "game" / "saves";
                        a.add(world_copy(w, to, folder, err) ? "Dünya kopyalandı: " + w.name + " -> " + catNames[c] + " (" + folder + ")"
                                                             : "Kopyalanamadı: " + err);
                    }
                ImGui::EndPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Çöpe taşı"))) g_md.trashAsk = w.folder;
        ImGui::EndDisabled();
        if (g_md.trashAsk == w.folder) {
            ImGui::TextColored(kWarn, "%s", T("Dünya .ppl_trash klasörüne taşınacak (geri alınabilir). Emin misin?"));
            ImGui::SameLine();
            if (ImGui::SmallButton(T("Evet, taşı"))) {
                fs::path moved;
                std::string err;
                a.add(world_trash(gd, w, moved, err) ? "Dünya çöpe taşındı: " + w.name + " (" + U(moved) + ")" : "Taşınamadı: " + err);
                g_md.trashAsk.clear();
                ImGui::PopID();
                reload(a, true);
                return;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(T("Vazgeç##trash"))) g_md.trashAsk.clear();
        }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 8));
    if (ImGui::CollapsingHeader(T("Yedekler"))) {
        if (g_md.backups.empty()) muted_wrapped(T("Henüz yedek yok."));
        for (std::size_t i = 0; i < g_md.backups.size() && i < 50; ++i) {
            ImGui::PushID(static_cast<int>(1000 + i));
            ImGui::TextUnformatted(U(g_md.backups[i].filename()).c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(a.job.busy());
            if (ImGui::SmallButton(T("Bu kategoriye geri yükle"))) {
                auto folder = std::make_shared<std::string>();
                auto err = std::make_shared<std::string>();
                a.job.start(T("Yedek geri yükleniyor"),
                            [zip = g_md.backups[i], saves = gd / "saves", folder, err](Job&) { return world_restore(zip, saves, *folder, *err); },
                            [&a, folder, err](bool ok) {
                                a.add(ok ? "Yedek geri yüklendi: " + *folder : "Geri yüklenemedi: " + *err);
                                reload(a, true);
                            });
            }
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        if (ImGui::Button(T("Yedek klasörünü aç"))) {
            std::error_code ec;
            fs::create_directories(backups, ec);
            open_folder(backups);
        }
    }
}

} // namespace

void media_reload(App& a) { reload(a, true); }

void page_media(App& a) {
    page_header(T("Galeri ve Dünyalar"), T("Ekran görüntülerin ve dünyaların. Dünya yedekleri sıkıştırılmadan zip olarak saklanır, silinen dünya çöpe taşınır."));
    if (a.watch.running() > 0) return muted_wrapped(T("Oyun açıkken bu sayfa dosya okumaz. Oyunu kapatınca listeler yenilenir."));
    const char* tabs[] = {T("Ekran görüntüleri"), T("Dünyalar")};
    static const Icon icons[] = {Icon::Image, Icon::Globe};
    const int before = g_md.tab;
    fx::segmented("##medya", tabs, icons, 2, g_md.tab);
    reload(a, before != g_md.tab);
    ImGui::Dummy(ImVec2(0, 6));
    if (g_md.tab == 0) gallery(a);
    else worlds(a);
}

} // namespace hl
