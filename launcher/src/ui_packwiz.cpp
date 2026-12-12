// ui_packwiz.cpp — v4.1 "Katalog için Paketle" sihirbazı (kategori çubuğu sağ tık menüsü). Üç adım:
//   1 Tarama     jar'ların SHA-256/SHA-512'si, Modrinth version_files sorgusu (Job içinde)
//   2 İnceleme   pakete girecek / dışarıda kalacak jar'lar (nedenleriyle), ad, etiket, açıklama, benchmark
//   3 Çıktı      <mcDir>/photonpulse/exports/<kimlik>.pplpack.json + GitHub Issue formu (kısa gönderim kodu)
// Launcher hiçbir GitHub hesabına ya da belirtecine dokunmaz: gönderim kullanıcının kendi tarayıcısında yapılır.
#include "app.h"
#include "catalog_pack.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;
namespace {

struct WizUi {
    bool         open = false;
    int          step = 0;  // 0 tarama, 1 inceleme, 2 çıktı
    std::string  catId, mc, err;
    PackScan     scan;
    char         name[48] = {0}, desc[256] = {0};
    int          tag = 0;
    bool         useBench = true;
    CatalogBench bench;
    CatalogPack  pack;
    fs::path     out;
    std::string  code, url;
    bool         fits = true, copied = false;
};
WizUi g_w;

CatalogBench latest_bench(const fs::path& gameDir) {
    CatalogBench b;
    const auto files = bench_new_files(gameDir, "");
    if (files.empty()) return b;
    std::string text, err;
    BenchResult r;
    if (!read_text(files.back(), text) || !bench_parse(text, r, err) || r.avgFps <= 0) return b;
    b.avgFps = r.avgFps, b.low1Fps = r.low1Fps, b.gpu = r.gpu.substr(0, 48);
    return b;
}

int default_tag(const std::string& catId) {
    for (int i = 0; i < 5; ++i)
        if (catId == kCatalogTags[i]) return i;
    return 0;
}

void start_scan(App& a) {
    auto scan = std::make_shared<PackScan>();
    auto err = std::make_shared<std::string>();
    const CatalogPost post = [](const std::string& url, const std::string& body, std::string& resp) {
        const HttpResult h = http_post(url, body, "application/json");
        if (!h.ok()) return false;
        resp = h.body;
        return true;
    };
    std::vector<fs::path> dirs = {a.user_dir(), P(active_target(a.cfg).gameDir) / "mods"};
    a.job.start(T("Katalog için paketleniyor"),
                [dirs, mc = g_w.mc, loader = a.cfg.selLoader, post, scan, err](Job& j) {
                    return catalog_pack_scan(dirs, mc, loader, post, &j, *scan, *err);
                },
                [scan, err](bool ok) {
                    if (!g_w.open) return;
                    g_w.err = ok ? "" : *err;
                    g_w.scan = *scan;
                    g_w.step = ok ? 1 : 0;
                });
}

void build_and_write(App& a) {
    const Category* k = category_find(a.cfg, g_w.catId);
    if (!k) return;
    category_capture(a.cfg);  // kaydedilmemiş çalışma ayarları (RAM, HUD) pakete girsin
    g_w.pack = catalog_pack_build(g_w.scan, *k, g_w.mc, g_w.name, kCatalogTags[g_w.tag], g_w.desc,
                                  g_w.useBench ? g_w.bench : CatalogBench{});
    std::string err;
    CatalogPack check;
    if (!catalog_parse_pack(catalog_pack_json(g_w.pack), check, err)) return void(g_w.err = err);  // bot ile aynı kurallar
    if (!catalog_pack_write(P(a.cfg.mcDir), g_w.pack, g_w.out, err)) return void(g_w.err = err);
    g_w.code = catalog_submit_code(g_w.pack);
    g_w.url = catalog_issue_url(g_w.pack, g_w.code, g_w.fits);
    g_w.err.clear(), g_w.step = 2, g_w.copied = false;
    a.add("Katalog paketi yazıldı: " + U(g_w.out) + " (" + std::to_string(g_w.pack.mods.size()) + " mod)");
}

void step_scan(App& a) {
    if (a.job.busy()) {
        ImGui::TextDisabled("%s %s", T("Taranıyor:"), a.job.stage_text().c_str());
        ImGui::ProgressBar(-1.f * static_cast<float>(ImGui::GetTime()), ImVec2(-1, 0), "");
    } else if (!g_w.err.empty()) {
        ImGui::TextColored(kWarn, "%s", g_w.err.c_str());
        if (ImGui::Button(T("Yeniden dene##paketle"))) g_w.err.clear(), start_scan(a);
    }
}

void step_review(App& a) {
    const int in = g_w.scan.included(), outN = static_cast<int>(g_w.scan.jars.size()) - in;
    row(T("Paket adı"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputText("##pkad", g_w.name, sizeof(g_w.name));
    row(T("Etiket"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##pketiket", catalog_tag_name(kCatalogTags[g_w.tag]))) {
        for (int i = 0; i < 5; ++i)
            if (ImGui::Selectable(catalog_tag_name(kCatalogTags[i]), g_w.tag == i)) g_w.tag = i;
        ImGui::EndCombo();
    }
    row(T("Açıklama"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::InputTextWithHint("##pkacik", T("isteğe bağlı, tek satır"), g_w.desc, sizeof(g_w.desc));
    if (g_w.bench.any()) {
        row(T("Benchmark"));
        ImGui::Checkbox("##pkbench", &g_w.useBench);
        ImGui::SameLine();
        ImGui::TextDisabled("%s %.0f FPS, %s %.0f FPS, %s", T("Ortalama"), g_w.bench.avgFps, T("%1 düşük"), g_w.bench.low1Fps,
                            g_w.bench.gpu.c_str());
    }
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::TextColored(kOk, "%s: %d", T("Pakete girecek (Modrinth'te doğrulandı)"), in);
    ImGui::BeginChild("##pkgir", ImVec2(0, 120), ImGuiChildFlags_Borders);
    for (const auto& j : g_w.scan.jars)
        if (j.known) {
            icon_inline(Icon::Check, ImGui::GetColorU32(kOk));
            ImGui::SameLine();
            ImGui::TextUnformatted(j.mod.file.c_str());
        }
    ImGui::EndChild();
    if (outN > 0) {
        ImGui::TextColored(kWarn, "%s: %d", T("Dışarıda kalacak"), outN);
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", T("Bu dosyalar Modrinth'te doğrulanamadığı için güvenlik gereği pakete eklenmedi. Paketi kuranlarda bu modlar olmayacak."));
        ImGui::PopTextWrapPos();
        ImGui::BeginChild("##pkdis", ImVec2(0, 100), ImGuiChildFlags_Borders);
        for (const auto& j : g_w.scan.jars)
            if (!j.known) {
                icon_inline(Icon::Warning, ImGui::GetColorU32(kWarn));
                ImGui::SameLine();
                ImGui::Text("%s  -  %s", j.file.c_str(), Ts(j.reason).c_str());
            }
        ImGui::EndChild();
    }
    if (!g_w.err.empty()) ImGui::TextColored(kWarn, "%s", g_w.err.c_str());
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::BeginDisabled(in == 0 || !catalog_valid_name(g_w.name));
    if (accent_button(T("Paketi oluştur"), ImVec2(180, 0))) build_and_write(a);
    ImGui::EndDisabled();
    if (in == 0) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", T("Modrinth'te doğrulanan mod yok, paket oluşturulamaz."));
    }
}

void step_done(App& a) {
    ImGui::TextColored(kOk, "%s", T("Paket hazır."));
    muted_wrapped(U(g_w.out).c_str());
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(T("GitHub'a Gönder tarayıcıda katalog deposunun paket formunu açar. GitHub'a giriş yapıp Submit demen yeterli. Bot paketi Modrinth'ten yeniden doğrular, SHA-256'ları kendisi hesaplar ve onaya gönderir."));
    if (!g_w.fits)
        ImGui::TextColored(kWarn, "%s", T("Paket kodu adres için çok uzun: kod panoya kopyalanır, formdaki Paket kodu alanına yapıştır."));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 4));
    if (fx::button(T("GitHub'a Gönder"), ImVec2(190, 34), true, Icon::Globe)) {
        if (!g_w.fits) ImGui::SetClipboardText(g_w.code.c_str()), g_w.copied = true;
        std::string err;
        if (!open_in_browser(g_w.url, err)) a.add("Tarayıcı açılamadı: " + err + " Adres: " + g_w.url);
    }
    ImGui::SameLine();
    if (fx::button(T("Kodu kopyala"), ImVec2(160, 34), false, Icon::Copy)) ImGui::SetClipboardText(g_w.code.c_str()), g_w.copied = true;
    ImGui::SameLine();
    if (fx::button(T("Klasörü aç"), ImVec2(140, 34), false, Icon::Folder) && !open_folder(g_w.out.parent_path()))
        a.add("Klasör açılamadı: " + U(g_w.out.parent_path()));
    if (g_w.copied) ImGui::TextDisabled("%s", T("Kod panoya kopyalandı."));
}

} // namespace

void packwiz_open(App& a, const std::string& catId) {
    if (a.job.busy() || a.watch.running() > 0) return;
    const Category* k = category_find(a.cfg, catId);
    if (!k) return;
    if (catId != a.cfg.activeCategory) category_switch(a, catId);
    g_w = WizUi{};
    g_w.open = true, g_w.catId = catId;
    g_w.mc = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    std::snprintf(g_w.name, sizeof(g_w.name), "%s", k->name.c_str());
    g_w.tag = default_tag(catId);
    g_w.bench = latest_bench(P(a.cfg.gameDir));
    start_scan(a);
}

void packwiz_popup(App& a) {
    const char* title = T("Katalog için Paketle##paketle");
    if (g_w.open && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowSize(ImVec2(640, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));  // tema penceresi 0 boşluk kullanır
    const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;
    const Category* k = category_find(a.cfg, g_w.catId);
    ImGui::TextDisabled("%s %s  |  Minecraft %s (%s)", T("Kategori:"), k ? k->name.c_str() : "-", g_w.mc.c_str(), a.cfg.selLoader.c_str());
    ImGui::Separator();
    if (g_w.step == 0) step_scan(a);
    else if (g_w.step == 1) step_review(a);
    else step_done(a);
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button(g_w.step == 2 ? T("Kapat##paketle") : T("Vazgeç##paketle"), ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (g_w.step == 0 && a.job.busy()) a.job.cancel = true;  // tarama yarıda bırakılır, sonucu yok sayılır
        g_w.open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace hl
