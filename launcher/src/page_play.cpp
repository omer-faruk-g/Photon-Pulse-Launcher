// page_play.cpp — Oyna sayfası: hesap, sürüm, bellek, sunucu sürümü, OYNA ve günlük.
#include "app.h"
#include "ui_fx.h"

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

// Sürüm seçici: kurulum profili (HybridEngine 1.21.7) + Mojang listesindeki daha yeni kararlı sürümler.
void version_combo(App& a) {
    const std::string homeLabel = std::string(kHomeMc) + (a.cfg.catLegacy ? " (HybridEngine)" : "");
    const std::string cur = a.cfg.selMc.empty() ? homeLabel : a.cfg.selMc;
    ImGui::SetNextItemWidth(kCtrlW - 170);
    if (ImGui::BeginCombo("##surum", cur.c_str(), ImGuiComboFlags_HeightLarge)) {
        a.fetch_versions();
        if (ImGui::Selectable(homeLabel.c_str(), a.cfg.selMc.empty()) && !a.cfg.selMc.empty()) {
            a.cfg.selMc.clear();
            config_save(a.cfg);
            a.add("Sürüm: " + homeLabel);
        }
        if (!a.versionsLoaded)
            ImGui::TextDisabled("%s", a.versionsErr.empty() ? T("Liste yükleniyor...") : a.versionsErr.c_str());
        for (const auto& v : a.versions) {
            if (ImGui::Selectable(v.id.c_str(), a.cfg.selMc == v.id) && a.cfg.selMc != v.id) {
                a.cfg.selMc = v.id;
                config_save(a.cfg);
                a.add("Sürüm: " + v.id + " (" + a.cfg.selLoader +
                      (!a.cfg.catLegacy && engine_supports(v.id) ? ", HybridEngine)" : ", HybridEngine'siz)"));
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(a.cfg.selMc.empty());
    int ld = a.cfg.selLoader == "quilt" ? 1 : 0;
    const int before = ld;
    ImGui::RadioButton(T("Fabric"), &ld, 0);
    ImGui::SameLine();
    ImGui::RadioButton(T("Quilt"), &ld, 1);
    if (ld != before) {
        a.cfg.selLoader = ld ? "quilt" : "fabric";
        config_save(a.cfg);
    }
    ImGui::EndDisabled();
    if (a.cfg.catLegacy)
        hint(T("Bu kategori kurulum profilini kullanır: HybridEngine 1.21.7'de modpack ile gelir. Diğer sürümler HybridEngine olmadan açılır."));
    else
        hint(T("HybridEngine bu kategoride 1.21.4, 1.21.7-1.21.8, 1.21.11 ve 26.4 sürümlerinde çalışır. Yeni bir sürümün oyun dosyaları ve Java'sı ilk OYNA'da indirilir."));
    const std::string mc = a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc;
    if (!a.cfg.catLegacy && engine_vulkan_default(mc))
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
void page_play(App& a) {
    page_header(T("Ana Ekran"), T("Kategoriyi, hesabı, sürümü ve belleği seç, ardından oyunu başlat."));
    theme_hint(a);  // v5.1: eski kullanıcıya bir kez
    category_bar(a);
    ImGui::Dummy(ImVec2(0, 6));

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
    ImGui::Dummy(ImVec2(0, 8));
    hud_card(a);
    ImGui::Dummy(ImVec2(0, 8));
    quick_cmds_card(a);
    job_status(a);

    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushFont(g_font.large);
    ImGui::BeginDisabled(a.job.busy() || (a.watch.running() > 0));
    const bool play = fx::play_button(T("OYNA"), ImVec2(260, 58));
    ImGui::EndDisabled();
    ImGui::PopFont();
    if (play) a.play();
    ImGui::SameLine(0, 22);
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, 2));
    if ((a.watch.running() > 0)) {
        ImGui::TextColored(kAccentHi, "%s", T("Oyun açık"));
        ImGui::TextDisabled("PID %ld  ·  %s", a.lastPid, T("launcher duraklatıldı"));
    } else if (a.lastPid) {
        ImGui::TextUnformatted(T("Oyun başlatıldı"));
        ImGui::TextDisabled("PID %ld", a.lastPid);
    } else {
        ImGui::TextUnformatted(T("Hazır"));
        ImGui::TextDisabled("%s", T("Modpack başlatmadan önce doğrulanır."));
    }
    ImGui::EndGroup();

    held_mods_card(a);
    ImGui::Dummy(ImVec2(0, 8));
    quick_servers_card(a);
    ImGui::Dummy(ImVec2(0, 8));
    card_begin("##gunluk", T("Günlük"), nullptr, std::max(170.f, ImGui::GetContentRegionAvail().y));
    ImGui::BeginChild("##gunlukic");
    ImGui::PushStyleColor(ImGuiCol_Text, kLogText);
    for (const auto& l : a.log) ImGui::TextWrapped("%s", l.c_str());
    ImGui::PopStyleColor();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    card_end();
}

} // namespace hl
