// page_mods.cpp — Modlar sayfası: mod klasörü, otomatik sürüm seçimi ve tarama sonucu.
#include "app.h"

namespace hl {
using namespace hl::ui;

void page_mods(App& a) {
    page_header(T("Modlar"), T("Fabric ve Quilt modlarını mod klasörüne bırak. OYNA'ya basınca uyumlu olanlar oyuna eklenir."));
    if (!a.modsScanned && !a.job.busy()) a.scan_mods_ui();

    const fs::path dir = user_mods_dir(P(a.cfg.mcDir));
    card_begin("##modklasor", T("Mod klasörü"), T("Modlar yeniden derlenmez. Jar dosyaları olduğu gibi kullanılır."));
    row(T("Klasör"));
    muted_wrapped(U(dir).c_str());
    row("");
    if (ImGui::Button(T("Mod klasörünü aç"), ImVec2(180, 0)) && !open_folder(dir)) a.add("Klasör açılamadı: " + U(dir));
    ImGui::SameLine();
    ImGui::BeginDisabled(a.job.busy());
    if (ImGui::Button(T("Yeniden tara"), ImVec2(140, 0))) a.scan_mods_ui();
    ImGui::EndDisabled();
    row(T("Sürüm seçimi"));
    if (ImGui::Checkbox(T("Sürümü modlara göre seç"), &a.cfg.autoVersion)) {
        config_save(a.cfg);
        a.scan_mods_ui();
    }
    hint(T("Açıkken seçili sürüm klasördeki modlara uymuyorsa OYNA, hepsine uyan en yeni Minecraft sürümüne geçer. Eksik bağımlılıklar OYNA sırasında Modrinth'ten indirilir. Forge ve NeoForge modları desteklenmez."));
    card_end();

    const ModPlan& p = a.modPlan;
    std::string title = "Bulunan modlar";
    if (a.modsScanned) title += " (" + std::to_string(p.mods.size()) + ")";
    card_begin("##modlar", title.c_str(),
               a.modsScanned ? ("Hedef: " + (p.mc == kHomeMc ? std::string(kHomeMc) + " (HybridEngine)" : p.mc + " " + p.loader)).c_str()
                             : nullptr);
    if (!a.modsScanned) {
        ImGui::TextDisabled("%s", T("Taranıyor..."));
    } else if (p.mods.empty()) {
        ImGui::TextDisabled("%s", T("Klasörde jar dosyası yok."));
    } else if (ImGui::BeginTable("##modtablo", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(T("Mod"), ImGuiTableColumnFlags_WidthStretch, 2.f);
        ImGui::TableSetupColumn(T("Sürüm"), ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableSetupColumn(T("Yükleyici"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(T("Durum"), ImGuiTableColumnFlags_WidthStretch, 2.6f);
        ImGui::TableHeadersRow();
        for (const auto& m : p.mods) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(m.name.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.file.c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", m.version.c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", m.loader.c_str());
            ImGui::TableNextColumn();
            if (m.problem.empty()) ImGui::TextColored(kOk, "%s", T("Uyumlu"));
            else ImGui::TextColored(kWarn, "%s", m.problem.c_str());
        }
        ImGui::EndTable();
    }
    for (const auto& n : p.notes) muted_wrapped(n.c_str());
    card_end();
}

} // namespace hl
