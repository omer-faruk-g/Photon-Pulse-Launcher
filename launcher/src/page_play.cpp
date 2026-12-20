// page_play.cpp — Oyna sayfası: hesap, sürüm, bellek, sunucu sürümü, OYNA ve günlük.
#include "app.h"
#include "ui_fx.h"
#include "loader_forge.h"

namespace hl {
using namespace hl::ui;
namespace {

// ViaFabricPlus hedef sürümü. Değer dosyadan okunur (oyun içinde seçilen de görünür), seçim hemen yazılır.
void proto_combo(App& a) {
    const fs::path gd = P(a.cfg.gameDir);
    if (!a.viaLoaded) {
        a.viaInstalled = via_installed(gd);
        a.viaCur = via_read(gd);
        a.viaLoaded = true;
    }
    if (!a.viaInstalled) {
        ImGui::TextDisabled("%s", T("ViaFabricPlus kurulu değil (modpack doğrulanınca kurulur)"));
        return;
    }
    int cur = a.viaCur.empty() ? 0 : -1;  // dosya yoksa ViaFabricPlus yerel sürümü kullanır
    for (int i = 0; i < kProtoCount; ++i)
        if (a.viaCur == kProtoOptions[i].name) cur = i;
    const std::string other = Ts("Oyun içinde seçilen: ") + a.viaCur;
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
    hint(T("İstemci 1.21.7 kalır. 1.21.7 ve daha eski sunuculara bağlanır. Çeviri ağ iş parçacığında yapılır."));
}

// Sürüm seçici: kurulum profili (HybridEngine 1.21.7) + Mojang listesindeki TÜM sürümler (v7.2: en eski alfadan en yeniye).
// v7.2: HybridEngine tam (1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4) ya da Lite (diğer Fabric 1.14+ ve Legacy Fabric
// 1.3.2-1.13.2 sürümleri); Fabric'i olmayan sürümler saf (vanilla) açılır.
void select_mc(App& a, const McVersion& v) {
    a.cfg.selMc = v.id;
    if (a.cfg.selLoader == "forge" && forge_possible(v.id, v.type)) {}           // v7.4: Forge kalır
    else if (a.cfg.selLoader == "neoforge" && neoforge_possible(v.id, v.type)) {}  // v7.4: NeoForge kalır
    else if (!fabric_possible(v.id, v.type)) a.cfg.selLoader = "vanilla";  // Fabric yok: saf Minecraft
    else if (loader_is_forge(a.cfg.selLoader)) a.cfg.selLoader = "fabric";
    else if (a.cfg.selLoader == "quilt" && !quilt_possible(v.id, v.type)) a.cfg.selLoader = "fabric";  // Legacy Fabric
    else if (a.cfg.selLoader == "vanilla" && engine_supports(v.id)) a.cfg.selLoader = "fabric";
    config_save(a.cfg);
    const bool he = engine_supports(v.id) && a.cfg.selLoader != "vanilla" && !loader_is_forge(a.cfg.selLoader);
    const char* tier = engine_full(v.id) ? ", HybridEngine)" : ", HybridEngine Lite)";
    const char* ld = a.cfg.selLoader == "fabric" && version_cmp(v.id, kMinFabricMc) < 0 ? "Legacy Fabric" : a.cfg.selLoader.c_str();
    a.add("Sürüm: " + v.id + " (" + ld + (he ? tier : ", HybridEngine'siz)"));
}

void version_combo(App& a) {
    const std::string homeLabel = std::string(kHomeMc) + (a.cfg.catLegacy ? " (HybridEngine)" : "");
    std::string cur = a.cfg.selMc.empty() ? homeLabel : a.cfg.selMc;
    if (!a.cfg.selMc.empty() && engine_supports(a.cfg.selMc) && a.cfg.selLoader != "vanilla" &&
        !loader_is_forge(a.cfg.selLoader))
        cur += engine_full(a.cfg.selMc) ? "  (HybridEngine)" : "  (HybridEngine Lite)";
    ImGui::SetNextItemWidth(kCtrlW - 170);
    ImGui::SetNextWindowSizeConstraints(ImVec2(380, 0), ImVec2(560, 460));
    if (ImGui::BeginCombo("##surum", cur.c_str(), ImGuiComboFlags_HeightLargest)) {
        a.fetch_versions();
        ImGui::SetNextItemWidth(150);
        ImGui::InputTextWithHint("##mcara", T("Ara (örn. 1.8.9)"), a.mcQuery, sizeof(a.mcQuery));
        ImGui::SameLine();
        ImGui::Checkbox(T("Snapshot"), &a.mcSnapshots);
        ImGui::SameLine();
        ImGui::Checkbox(T("Beta/Alfa"), &a.mcOld);
        ImGui::SameLine();
        ImGui::Checkbox(T("Eskiden yeniye"), &a.mcOldestFirst);
        ImGui::Separator();
        if (ImGui::Selectable(homeLabel.c_str(), a.cfg.selMc.empty()) && !a.cfg.selMc.empty()) {
            a.cfg.selMc.clear();
            config_save(a.cfg);
            a.add("Sürüm: " + homeLabel);
        }
        if (!a.versionsLoaded)
            ImGui::TextDisabled("%s", a.versionsErr.empty() ? T("Liste yükleniyor...") : a.versionsErr.c_str());
        const auto shown = versions_filter(a.versions, a.mcSnapshots, a.mcOld, a.mcQuery, a.mcOldestFirst);
        if (a.versionsLoaded) ImGui::TextDisabled(T("%d sürüm"), static_cast<int>(shown.size()));
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(shown.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const McVersion& v = *shown[static_cast<std::size_t>(i)];
                std::string label = v.id;
                if (v.type == "snapshot") label += std::string("   ") + T("snapshot");
                else if (v.type == "old_beta") label += std::string("   ") + T("beta");
                else if (v.type == "old_alpha") label += std::string("   ") + T("alfa");
                if (engine_full(v.id)) label += "   HybridEngine";
                else if (engine_supports(v.id) && v.type == "release") label += "   HybridEngine Lite";
                ImGui::PushID(i);
                if (ImGui::Selectable(label.c_str(), a.cfg.selMc == v.id) && a.cfg.selMc != v.id) select_mc(a, v);
                ImGui::PopID();
            }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const std::string type = a.mc_type(a.cfg.selMc);
    const bool fabricOk = !a.cfg.selMc.empty() && fabric_possible(a.cfg.selMc, type);
    const bool quiltOk = !a.cfg.selMc.empty() && quilt_possible(a.cfg.selMc, type);
    const bool legacyFabric = fabricOk && version_cmp(a.cfg.selMc, kMinFabricMc) < 0;
    ImGui::BeginDisabled(a.cfg.selMc.empty());
    const bool forgeOk = !a.cfg.selMc.empty() && !a.cfg.catLegacy && forge_possible(a.cfg.selMc, type);
    const bool neoOk = !a.cfg.selMc.empty() && !a.cfg.catLegacy && neoforge_possible(a.cfg.selMc, type);
    static const char* const kLd[] = {"fabric", "quilt", "vanilla", "forge", "neoforge"};
    int ld = 0;
    for (int i = 0; i < 5; ++i)
        if (a.cfg.selLoader == kLd[i]) ld = i;
    const int before = ld;
    // 7.4: beş seçenek dar pencerede taşmasın: sığmayan seçenek alt satıra iner.
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    float startX = 0;
    auto radio = [&](const char* label, int v, bool enabled, bool first) {
        if (first) {
            startX = ImGui::GetCursorPosX();
        } else {
            const float w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label).x;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w <= right) ImGui::SameLine();
            else ImGui::SetCursorPosX(startX);  // alt satırda da aynı sütundan başla
        }
        ImGui::BeginDisabled(!enabled);
        ImGui::RadioButton(label, &ld, v);
        ImGui::EndDisabled();
    };
    radio(legacyFabric ? T("Legacy Fabric") : T("Fabric"), 0, fabricOk, true);
    radio(T("Quilt"), 1, quiltOk, false);
    radio(T("Saf"), 2, true, false);
    radio(T("Forge"), 3, forgeOk, false);  // v7.4: Forge / NeoForge (HybridEngine'siz)
    radio(T("NeoForge"), 4, neoOk, false);
    if (ld != before) {
        a.cfg.selLoader = kLd[ld];
        if (loader_is_forge(a.cfg.selLoader)) a.cfg.autoVersion = false, a.cfg.selLoaderVer.clear();  // sürüm Fabric modlarına göre seçilemez
        config_save(a.cfg);
    }
    ImGui::EndDisabled();
    const bool noEngine = !a.cfg.selMc.empty() && (!engine_supports(a.cfg.selMc) || a.cfg.selLoader == "vanilla");
    if (!a.cfg.selMc.empty() && loader_is_forge(a.cfg.selLoader)) {
        hint(a.cfg.selLoader == "forge"
                 ? T("Forge: resmi Forge kurucusu ilk OYNA'da arka planda çalışır (1-3 dk). Mod klasöründeki jar'lar olduğu gibi eklenir. HybridEngine Fabric modudur, Forge'da açılmaz.")
                 : T("NeoForge: resmi NeoForge kurucusu ilk OYNA'da arka planda çalışır (1-3 dk). Mod klasöründeki jar'lar olduğu gibi eklenir. HybridEngine Fabric modudur, NeoForge'da açılmaz."));
        if (!a.cfg.selLoaderVer.empty()) ImGui::TextDisabled("%s %s", T("Yükleyici sürümü:"), a.cfg.selLoaderVer.c_str());
    } else if (a.cfg.catLegacy && a.cfg.selMc.empty()) {
        hint(T("Bu kategori kurulum profilini kullanır: HybridEngine 1.21.7'de modpack ile gelir. Diğer sürümler kendi profillerine HybridEngine (tam ya da Lite) alır."));
    } else if (noEngine) {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
        ImGui::TextWrapped("%s", engine_supports(a.cfg.selMc) && fabricOk
                                     ? T("Saf seçildi: oyun HybridEngine olmadan açılır. HybridEngine için Fabric seç.")
                                     : T("Bu sürüm için Fabric ya da Legacy Fabric yok: saf (vanilla) Minecraft olarak açılır. Launcher'ın Java ayarları (G1, bellek) yine uygulanır."));
        ImGui::PopStyleColor();
        hint(T("HybridEngine tam sürüm: 1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4. HybridEngine Lite: diğer tüm 1.14+ sürümleri ve Legacy Fabric ile 1.3.1 - 1.8.9 arasındaki 31 sürüm, 1.9.4, 1.10.2, 1.11.2, 1.12.2, 1.13.2."));
    } else if (!a.cfg.selMc.empty() && !engine_full(a.cfg.selMc)) {
        hint(T("HybridEngine Lite: C++ motoru (işletim sistemi ayarları), FPS/CPS/ping HUD'u, kısa komutlar, Mod FPS Analizi ve kart tuşu. Render ölçeği, kare üretimi, Hi-Z ve oyuncu LOD yalnızca tam sürümlerde (1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4). Oyun Java 21 ile açılır."));
        if (legacyFabric)
            hint(T("1.14 öncesi sürümler Legacy Fabric ile açılır. HUD 1.6.4 - 1.12.2 arasında var, kısa komutlar ve ping bu sürümlerde yok."));
    } else {
        hint(T("HybridEngine bu kategoride her sürümde çalışır: 1.21.4, 1.21.7-1.21.8, 1.21.11 ve 26.4'te tam, diğerlerinde Lite. Yeni bir sürümün oyun dosyaları ve Java'sı ilk OYNA'da indirilir."));
    }
    const std::string mc = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    if (!noEngine && engine_vulkan_default(mc))
        hint(T("26.4 ve sonrası varsayılan olarak Vulkan ile çizer. HybridEngine çiziciyi kendisi algılar: render ölçeği Vulkan ve OpenGL'de çalışır, kare üretimi ve Hi-Z şimdilik yalnızca 1.21.7-1.21.8 OpenGL'de. Seçim: Ayarlar > Performans > Grafik Arka Ucu."));
    gfx_play_status(a);  // v5.0
}

// Etkin hesap seçici; hesap ekleme/silme Hesaplar sayfasında.
void account_combo(App& a) {
    const Account* cur = a.accs.active_account();
    std::string label = cur ? cur->name : std::string(T("Hesap yok"));
    if (cur && cur->type != AccType::Offline) label += std::string("  (") + T(acc_type_label(cur->type)) + ")";
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##hesap", label.c_str())) {
        for (const Account& x : a.accs.list) {
            ImGui::PushID(x.id.c_str());
            std::string l = x.name + "  (" + T(acc_type_label(x.type)) + ")";
            if (ImGui::Selectable(l.c_str(), cur && x.id == cur->id)) a.select_account(x.id);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (cur && cur->locked() && !a.is_unlocked(cur->id)) hint(T("Bu hesap şifreli: OYNA'ya basınca şifre sorulur."));
    if (cur && cur->type == AccType::Microsoft && cur->mcToken.empty())
        hint(T("Microsoft oturumu yok: Hesaplar sayfasından yeniden giriş yap."));
}

// Arka plan işi sürerken ilerleme ve iptal.
void job_status(App& a) {
    if (!a.job.busy()) return;
    card_begin("##is", a.job.title().c_str());
    ImGui::TextUnformatted(a.job.stage_text().c_str());
    char over[64];
    std::snprintf(over, sizeof(over), "%d / %d", a.job.done.load(), a.job.total.load());
    ImGui::ProgressBar(a.job.fraction(), ImVec2(kCtrlW + 120, 0), a.job.total.load() > 0 ? over : "");
    ImGui::SameLine();
    if (ImGui::Button(T("İptal"), ImVec2(90, 0))) a.job.cancel = true;
    card_end();
}

} // namespace

// ---- Sayfalar ----
namespace {

void play_main(App& a) {
    update_hint(a);  // v6.5: indirilmiş güncelleme hazırsa
    theme_hint(a);  // v6.3 öncesi kullanıcıya bir kez "yeni görünüm" şeridi
    hero_card(a);   // vitrin: kategori, rozetler, OYNA, Hızlı Sunucu Girişi
    job_status(a);
    held_mods_card(a);
    hunt_card(a);  // v7.7 Mod Avcısı (yalnızca av sürerken)

    card_begin("##profil", T("Profil"));
    row(T("Hesap"));
    account_combo(a);
    // Şifresiz hesabın adı burada da değiştirilebilir (UUID addan türetilir).
    Account* cur = a.accs.find(a.accs.active);
    if (cur && cur->type == AccType::Offline) {
        row(T("Oyuncu adı"));
        ImGui::SetNextItemWidth(kCtrlW - 110);
        ImGui::InputText("##ad", a.name, sizeof(a.name), ImGuiInputTextFlags_CharsNoBlank);
        ImGui::SameLine();
        const bool ok = valid_username(a.name);
        ImGui::BeginDisabled(!ok || cur->name == a.name);
        if (ImGui::Button(T("Kaydet##ad"), ImVec2(100, 0))) {
            cur->name = a.name;
            cur->uuid = offline_uuid(cur->name);
            a.save_accounts();
            a.sync_active_name();
            a.add("Oyuncu adı: " + cur->name + " (çevrimdışı UUID " + cur->uuid + ")");
        }
        ImGui::EndDisabled();
        if (!ok) {
            ImGui::Indent(kLabelW - kCardPadX);
            ImGui::TextColored(kWarn, "%s", T("3-16 karakter: harf, rakam, alt çizgi"));
            ImGui::Unindent(kLabelW - kCardPadX);
        }
    }
    row(T("Bellek"));
    ImGui::SetNextItemWidth(kCtrlW);
    ImGui::SliderInt("##bellek", &a.cfg.xmxMb, 1024, 16384, "%d MB", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemDeactivatedAfterEdit()) config_save(a.cfg);
    row(T("Sürüm"));
    version_combo(a);
    const LaunchTarget t = active_target(a.cfg);
    if (t.home) {
        row(T("Sunucu sürümü"));
        proto_combo(a);
    }
    row(T("Oyun klasörü"));
    muted_wrapped(t.gameDir.c_str());
    card_end();
    hud_card(a);
    quick_cmds_card(a);
    quick_servers_card(a);
    card_begin("##gunluk", T("Günlük"), nullptr, std::max(170.f, ImGui::GetContentRegionAvail().y));
    ImGui::BeginChild("##gunlukic");
    ImGui::PushStyleColor(ImGuiCol_Text, kLogText);
    for (const auto& l : a.log) ImGui::TextWrapped("%s", l.c_str());
    ImGui::PopStyleColor();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    card_end();
}

} // namespace

// v6.3 Pro Client: geniş pencerede vitrin + ayarlar solda, 300 px sağ panel (dönen skin, sistem, son benchmark).
// 1100 px'ten dar içerikte sağ panel vitrin akışının altına iner.
void page_play(App& a) {
    const float avail = ImGui::GetContentRegionAvail().x;
    constexpr float kRight = 300.f, kGap = 22.f;
    if (avail >= 1100.f - 140.f) {  // içerik alanı = pencere - ince menü - kenar boşlukları
        ImGui::BeginChild("##oyna_sol", ImVec2(avail - kRight - kGap, 0), 0, ImGuiWindowFlags_NoBackground);
        play_main(a);
        ImGui::EndChild();
        ImGui::SameLine(0, kGap);
        ImGui::BeginChild("##oyna_sag", ImVec2(kRight, 0), 0, ImGuiWindowFlags_NoBackground);
        side_panel(a);
        ImGui::EndChild();
    } else {
        play_main(a);
        side_panel(a);
    }
}

} // namespace hl
