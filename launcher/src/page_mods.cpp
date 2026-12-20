// page_mods.cpp — Modlar sayfası: mod klasörü, otomatik sürüm seçimi ve tarama sonucu.
#include "app.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;

namespace {
void installed_mods(App& a) {
    if (!a.modsScanned && !a.job.busy()) a.scan_mods_ui();

    const fs::path dir = category_mods_dir(a.cfg);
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
    held_mods_card(a);
    disabled_by_ppl_card(a);
    hunt_card(a, true);  // v7.7 Mod Avcısı: başlat ya da süren av
}
} // namespace

void page_mods(App& a) {
    page_header(T("Modlar"), T("Fabric ve Quilt modlarını mod klasörüne bırak. OYNA'ya basınca uyumlu olanlar oyuna eklenir."));
    // v3.6: ImGui sekme çubuğu yerine kayan vurgulu bölmeli seçici.
    static int tab = 0;
    const char* names[] = {T("Kurulu modlar"), T("Mağaza (Modrinth)")};
    static const Icon icons[] = {Icon::Folder, Icon::Search};
    fx::segmented("##modsekme", names, icons, 2, tab);
    if (tab == 0) installed_mods(a);
    else store_section(a);
}

void held_mods_card(App& a) {
    if (a.held.empty()) return;
    ImGui::Dummy(ImVec2(0, 8));
    card_begin("##bekleyen", T("Kararını bekleyen modlar"),
               T("Modrinth'te doğrulanmadı. VirusTotal sonucuna bakıp karar ver. O zamana kadar mod oyuna eklenmez. Sayfa Item not found diyorsa dosya VirusTotal'da hiç taranmamıştır: VirusTotal'a yükle ile tarat."));
    for (std::size_t i = 0; i < a.held.size(); ++i) {
        const VtJar& m = a.held[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(m.name.c_str());
        ImGui::TextDisabled("SHA-256 %s", m.sha256.c_str());
        if (ImGui::Button(T("VirusTotal'da aç"))) a.open_vt(m);
        ImGui::SameLine();
        if (ImGui::Button(T("VirusTotal'a yükle"))) a.upload_vt(m);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Sayfa Item not found diyorsa VirusTotal bu dosyayı hiç görmemiştir. Yükleme sayfası açılır ve dosya Gezgin'de seçili gelir, tarayıcıya sürükle."));
        ImGui::SameLine();
        const bool approve = accent_button(T("Modu Onayla"), ImVec2(0, 0));
        ImGui::SameLine();
        const bool disable = ImGui::Button(T("Devre Dışı Bırak"));
        ImGui::PopID();
        if (approve || disable) {
            if (approve) a.approve_held(i);
            else a.disable_held(i);
            break;  // liste değişti
        }
        if (i + 1 < a.held.size()) ImGui::Separator();
    }
    card_end();
}

void vt_popup(App& a) {
    const char* title = T("Doğrulanmamış mod##vt");
    if (a.vtAskOpen && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (!open) return;
    ImGui::TextWrapped("%s", T("Modrinth'te doğrulanmamış mod tespit edildi. Kendi tarayıcınız üzerinden VirusTotal ile kontrol edilsin mi?"));
    ImGui::Dummy(ImVec2(0, 2));
    for (const auto& m : a.vtAsk) ImGui::BulletText("%s", m.name.c_str());
    ImGui::Dummy(ImVec2(0, 4));
    int choice = -1;
    if (accent_button(T("Evet##vt"), ImVec2(150, 0))) choice = 0;
    ImGui::SameLine();
    if (ImGui::Button(T("Hayır##vt"), ImVec2(150, 0))) choice = 1;
    ImGui::SameLine();
    if (ImGui::Button(T("Şimdi Değil##vt"), ImVec2(150, 0))) choice = 2;
    if (choice >= 0) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        a.answer_vt(choice);
        return;
    }
    ImGui::EndPopup();
}

} // namespace hl
