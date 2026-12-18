// ui_import.cpp — v7.4 "İçe aktar" penceresi: .mrpack / CurseForge .zip / Prism dışa aktarımı ve başka launcher'lardan
// instance taşıma. Mantık modpack_import.cpp'de; burada dosya seçici, özet penceresi ve Job'lar.
// Her içe aktarma yeni bir kategori oluşturur (mevcut kategorilere dokunmaz). Oyun açıkken düğmeler kapalıdır.
#include <cstdio>

#include "app.h"
#include "modpack_import.h"
#include "ui_fx.h"
#include "ui_icons.h"

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

namespace hl {
using namespace hl::ui;

namespace {

struct ImportUi {
    bool        open = false, openReq = false;
    bool        migrate = false;   // true: başka launcher listesi
    fs::path    file;              // seçilen paket
    ImportPlan  plan;
    std::string err;
    std::vector<ImportSource> sources;
    bool        sourcesLoaded = false;
    int         pick = -1;
    bool        copySaves = true, optional = true;
    std::vector<std::string> manual;  // son içe aktarmada elle indirilecekler
};
ImportUi g_imp;

std::string env_get(const char* k) {
    const char* v = std::getenv(k);
    return v ? v : "";
}

std::string loader_label(const std::string& l) {
    if (l == "neoforge") return "NeoForge";
    if (l == "forge") return "Forge";
    if (l == "quilt") return "Quilt";
    if (l == "fabric") return "Fabric";
    return T("Saf");
}

std::string kind_label(const std::string& k) {
    if (k == "mrpack") return "Modrinth (.mrpack)";
    if (k == "curseforge") return "CurseForge (.zip)";
    if (k == "prism" || k == "prism-zip") return "Prism Launcher";
    if (k == "curseforge-app") return T("CurseForge uygulaması");
    if (k == "modrinth-app") return "Modrinth App";
    if (k == "official") return T("Resmi launcher");
    return k;
}

// Kullanıcının seçtiği dosya (iptal: boş). Windows'ta sistem penceresi, Linux'ta zenity/kdialog, macOS'ta osascript.
std::string pick_pack_file() {
#ifdef _WIN32
    wchar_t buf[2048] = {0};
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.lpstrFilter = L"Modpack (*.mrpack;*.zip)\0*.mrpack;*.zip\0\0";
    of.lpstrFile = buf;
    of.nMaxFile = 2048;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return "";
    return U(fs::path(buf));
#else
    std::string cmd;
    if (is_macos())
        cmd = "osascript -e 'POSIX path of (choose file of type {\"mrpack\", \"zip\", \"public.zip-archive\"} with prompt \"Modpack\")' 2>/dev/null";
    else if (!find_in_path("zenity").empty())
        cmd = "zenity --file-selection --title=Modpack --file-filter='Modpack | *.mrpack *.zip' 2>/dev/null";
    else if (!find_in_path("kdialog").empty())
        cmd = "kdialog --getopenfilename . 'Modpack (*.mrpack *.zip)' 2>/dev/null";
    else
        return "";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return "";
    char line[4096] = {0};
    std::string out;
    if (std::fgets(line, sizeof(line), p)) out = line;
    pclose(p);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
#endif
}

std::string unique_name(const Config& c, std::string name) {
    if (name.size() > 20) name = name.substr(0, 20);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (!valid_category_name(name)) name = T("İçe aktarılan");
    std::string pick = name;
    for (int n = 2; n < 100; ++n) {
        bool used = false;
        for (const auto& k : c.categories) used |= k.name == pick;
        if (!used) break;
        pick = name + " (" + std::to_string(n) + ")";
    }
    return pick;
}

void inspect(App& a, const fs::path& file) {
    if (a.job.busy()) return;
    auto plan = std::make_shared<ImportPlan>();
    auto err = std::make_shared<std::string>();
    a.job.start(T("Paket okunuyor"), [file, plan, err](Job&) { return import_inspect_file(file, *plan, *err); },
                [&a, file, plan, err](bool ok) {
                    g_imp = ImportUi{};
                    g_imp.file = file, g_imp.plan = *plan, g_imp.err = ok ? "" : *err;
                    g_imp.openReq = true;
                    if (!ok) a.add("Paket okunamadı: " + *err);
                });
}

void run_import(App& a) {
    if (a.job.busy()) return;
    ImportPlan plan = g_imp.plan;
    // Kategori arayüz iş parçacığında oluşturulur; dosyalar Job'da kategorinin klasörlerine iner.
    const std::string id = category_add(a.cfg, unique_name(a.cfg, plan.name));
    Category* k = id.empty() ? nullptr : category_find(a.cfg, id);
    if (!k) return a.add(std::string("Kategori eklenemedi (en fazla ") + std::to_string(kMaxCategories) + ")");
    k->selMc = plan.mc;
    k->selLoader = plan.mc.empty() ? "fabric" : normalize_loader(plan.loader);
    k->loaderVer = loader_is_forge(k->selLoader) ? plan.loaderVer : "";
    k->autoVersion = plan.mc.empty();  // sürüm bilinmiyorsa modlara göre
    k->analysis = false;
    config_save(a.cfg);
    const fs::path root = category_root(a.cfg, id);
    ImportNet net;
    net.cfApiKey = a.cfg.cfApiKey;
    net.post = [](const std::string& url, const std::string& body, const std::vector<std::string>& h) {
        return http_post(url, body, "application/json", h);
    };
    ImportOptions o;
    o.copySaves = g_imp.copySaves, o.includeOptional = g_imp.optional;
    auto res = std::make_shared<ImportResult>();
    auto err = std::make_shared<std::string>();
    auto p = std::make_shared<ImportPlan>(plan);
    const std::string catName = k->name;
    a.job.start(T("İçe aktarılıyor"),
                [net, p, o, res, err, file = g_imp.file, root](Job& j) {
                    if (!import_resolve_cf(net, *p, *err)) return false;
                    return import_run(net, *p, file, root / "mods", root / "game", o, &j, *res, *err);
                },
                [&a, id, res, err, p, catName](bool ok) {
                    for (const auto& w : p->warnings) a.add("İçe aktarma: " + w);
                    if (!ok) return a.add("İçe aktarma başarısız (" + catName + "): " + *err + ". Kategori listede kaldı, silebilir ya da yeniden deneyebilirsin.");
                    for (const auto& s : res->sha256s)
                        if (!a.approved().count(s)) a.cfg.approvedMods.push_back(s);  // yayıncı özetiyle doğrulandı
                    config_save(a.cfg);
                    a.add("İçe aktarıldı: " + catName + " (" + std::to_string(res->downloaded) + " indirildi, " + std::to_string(res->copied) +
                          " kopyalandı, " + std::to_string(res->overrides) + " paket dosyası)");
                    g_imp.manual = res->manual;
                    for (const auto& m : res->manual) a.add("Elle indir: " + m);
                    category_switch(a, id);
                });
    g_imp.open = false;
}

void load_sources(App& a) {
    if (a.job.busy()) return;
    auto out = std::make_shared<std::vector<ImportSource>>();
    a.job.start(T("Launcher'lar aranıyor"),
                [out, mc = P(a.cfg.mcDir)](Job&) {
                    *out = import_find_sources(mc, host_os(), env_get);
                    return true;
                },
                [out](bool) {
                    g_imp.sources = *out;
                    g_imp.sourcesLoaded = true;
                    g_imp.pick = g_imp.sources.empty() ? -1 : 0;
                });
}

void summary(const ImportPlan& p) {
    ImGui::TextColored(kAccentHi, "%s", p.name.c_str());
    ImGui::TextDisabled("%s  |  Minecraft %s  |  %s%s%s", kind_label(p.kind).c_str(), p.mc.empty() ? T("otomatik") : p.mc.c_str(),
                        loader_label(p.loader).c_str(), p.loaderVer.empty() ? "" : " ", p.loaderVer.c_str());
    if (!p.files.empty()) ImGui::Text(T("%d dosya indirilecek"), static_cast<int>(p.files.size()));
    if (p.kind == "curseforge")
        hint(T("CurseForge dosyaları CurseForge'un kendi sunucusundan iner. Özeti olmayan jar'lar OYNA'da Modrinth ve VirusTotal denetiminden geçer."));
    if (loader_is_forge(p.loader))
        hint(T("Forge / NeoForge paketi: resmi kurucu ilk OYNA'da çalışır. HybridEngine Fabric modudur, bu kategoride açılmaz."));
    for (const auto& w : p.warnings) ImGui::TextColored(kWarn, "%s", w.c_str());
}

} // namespace

void import_pick_file(App& a) {
    const std::string f = pick_pack_file();
    if (f.empty()) {
        if (!is_windows() && !is_macos() && find_in_path("zenity").empty() && find_in_path("kdialog").empty())
            a.add("Dosya seçici yok (zenity / kdialog). Paketi launcher penceresine sürükleyip bırak.");
        return;
    }
    inspect(a, P(f));
}

bool import_try_drop(App& a, const char* path) {
    std::string l = path ? path : "";
    for (auto& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool mr = l.size() > 7 && l.compare(l.size() - 7, 7, ".mrpack") == 0;
    const bool zip = l.size() > 4 && l.compare(l.size() - 4, 4, ".zip") == 0;
    if (!mr && !zip) return false;
    if (a.watch.running() > 0) return a.add("Oyun açıkken içe aktarılamaz."), true;
    inspect(a, P(path));
    return true;
}

void import_open_migrate(App& a) {
    g_imp = ImportUi{};
    g_imp.migrate = true;
    g_imp.openReq = true;
    load_sources(a);
}

void import_popup(App& a) {
    const char* title = T("İçe aktar##imp");
    if (g_imp.openReq) ImGui::OpenPopup(title), g_imp.openReq = false, g_imp.open = true;
    ImGui::SetNextWindowSize(ImVec2(620, 0));
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    const bool busy = a.job.busy() || a.watch.running() > 0;
    if (g_imp.migrate) {
        ImGui::TextWrapped("%s", T("Prism Launcher, CurseForge uygulaması, Modrinth App ve resmi launcher'daki kurulumlar. Seçtiğin kurulum yeni bir kategoriye kopyalanır, kaynağına dokunulmaz."));
        ImGui::Dummy(ImVec2(0, 4));
        if (!g_imp.sourcesLoaded) {
            ImGui::TextDisabled("%s", T("Aranıyor..."));
        } else if (g_imp.sources.empty()) {
            ImGui::TextDisabled("%s", T("Bu bilgisayarda başka launcher kurulumu bulunamadı. Prism'den .zip, CurseForge'dan .zip ya da Modrinth'ten .mrpack dışa aktarıp buraya sürükleyebilirsin."));
        } else if (ImGui::BeginChild("##kaynaklar", ImVec2(0, 240), ImGuiChildFlags_Borders)) {
            for (int i = 0; i < static_cast<int>(g_imp.sources.size()); ++i) {
                const auto& s = g_imp.sources[static_cast<std::size_t>(i)];
                const std::string label = s.name + "   " + kind_label(s.kind) + "   " + (s.mc.empty() ? T("sürüm otomatik") : s.mc) +
                                          (s.loader.empty() || s.loader == "vanilla" ? "" : " " + loader_label(s.loader));
                ImGui::PushID(i);
                if (ImGui::Selectable(label.c_str(), g_imp.pick == i)) g_imp.pick = i;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", U(s.gameDir).c_str());
                ImGui::PopID();
            }
        }
        if (g_imp.sourcesLoaded && !g_imp.sources.empty()) ImGui::EndChild();
        ImGui::Checkbox(T("Dünyaları da kopyala (saves)"), &g_imp.copySaves);
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::BeginDisabled(busy || g_imp.pick < 0);
        if (accent_button(T("Taşı##imp"), ImVec2(140, 0)) && g_imp.pick >= 0) {
            std::string err;
            if (import_plan_from_source(g_imp.sources[static_cast<std::size_t>(g_imp.pick)], g_imp.plan, err)) run_import(a);
            else a.add("Taşınamadı: " + err);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
    } else {
        if (!g_imp.err.empty()) {
            ImGui::TextColored(kWarn, "%s", g_imp.err.c_str());
            hint(T("Desteklenenler: Modrinth .mrpack, CurseForge modpack .zip (manifest.json), Prism Launcher dışa aktarımı (.zip)."));
        } else {
            summary(g_imp.plan);
            if (g_imp.plan.kind == "mrpack") ImGui::Checkbox(T("İsteğe bağlı dosyaları da kur"), &g_imp.optional);
            ImGui::Dummy(ImVec2(0, 4));
            ImGui::BeginDisabled(busy);
            if (accent_button(T("İçe aktar##imp"), ImVec2(140, 0))) {
                run_import(a);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Kapat##imp"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup(), g_imp.open = false;
    ImGui::EndPopup();
}

// Ayarlar ya da Katalog sayfasındaki "İçe aktar" kartı.
void import_card(App& a) {
    const bool locked = a.watch.running() > 0 || a.job.busy();
    ImGui::BeginDisabled(locked);
    if (fx::button(T("Modpack dosyası seç##impfile"), ImVec2(220, 34), true, Icon::Download)) import_pick_file(a);
    ImGui::SameLine();
    if (fx::button(T("Başka launcher'dan taşı##impmig"), ImVec2(240, 34), false, Icon::Folder)) import_open_migrate(a);
    ImGui::EndDisabled();
    hint(T(".mrpack (Modrinth, Prism, PPL), CurseForge .zip ve Prism dışa aktarımları yeni bir kategori olarak açılır. Dosyayı pencereye sürükleyip bırakmak da yeter."));
    if (!g_imp.manual.empty()) {
        ImGui::TextColored(kWarn, "%s", T("Elle indirilmesi gereken dosyalar (yazarı dağıtımı kapatmış):"));
        for (const auto& m : g_imp.manual) muted_wrapped(m.c_str());
    }
}

} // namespace hl
