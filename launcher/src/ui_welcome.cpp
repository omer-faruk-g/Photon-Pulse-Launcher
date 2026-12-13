// ui_welcome.cpp — v5.1 ilk açılış karşılama sihirbazı: 3 adım (tema seçimi, donanım ve Vulkan özeti, hazır kategori).
// launcher.json yokken (ilk açılış) kendiliğinden açılır. Bitirince ya da "Atla" ile "onboarded": true yazılır.
// Ayarlar > Genel'deki "Karşılama sihirbazını aç" ile yeniden açılır. Tam pencere bir cam kart olarak alttaki arayüzün
// üstüne çizilir. Adım geçişleri 150 ms solma + kayma. Oyun açıkken sihirbaz çizilmez (launcher zaten uyur).
#include <cmath>

#include "app.h"
#include "gfx_select.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;

namespace {

struct Welcome {
    bool        open = false, decided = false;
    int         step = 0, from = 0;
    double      at = -1.0;    // son adım değişimi
    std::string category;     // 3. adımda seçilen kategori kimliği
    std::string cpu;          // önbellek: işlemci adı (kayıt defteri/proc bir kez okunur)
    long long   ramMb = -1;
    bool        ramApplied = false;
};
Welcome g_w;
constexpr int kSteps = 3;

void go(int step) {
    if (step == g_w.step) return;
    g_w.from = g_w.step, g_w.step = step, g_w.at = ImGui::GetTime();
}

void finish(App& a, bool skipped) {
    if (!skipped && !g_w.category.empty() && g_w.category != a.cfg.activeCategory && category_find(a.cfg, g_w.category))
        category_switch(a, g_w.category);
    a.cfg.onboarded = true, a.cfg.themeHintSeen = true;
    a.add(config_save(a.cfg) ? (skipped ? "Karşılama sihirbazı atlandı." : "Karşılama tamamlandı.") : "launcher.json yazılamadı");
    g_w.open = false;
}

void step_dots(ImDrawList* dl, ImVec2 p) {
    for (int i = 0; i < kSteps; ++i) {
        const float on = fx::tween(ImGui::GetID(i + 1), i == g_w.step ? 1.f : 0.f, 18.f);
        const float w = 10.f + 22.f * on, x = p.x + static_cast<float>(i) * 22.f + (i > g_w.step ? 22.f : 0.f);
        const ImVec4 c = i <= g_w.step ? kAccent : with_alpha(kMuted, 0.45f);
        dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + w, p.y + 8), ImGui::GetColorU32(c), 4.f);
    }
}

// Başlıklı satır: solda yuvarlak ikon rozeti, sağda başlık ve açıklama.
void info_row(Icon icon, const char* title, const std::string& body, ImVec4 tint) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddCircleFilled(ImVec2(p.x + 22, p.y + 22), 22.f, ImGui::GetColorU32(with_alpha(tint, kLight ? 0.18f : 0.16f)));
    draw_icon(dl, icon, ImVec2(p.x + 22, p.y + 22), 22.f, ImGui::GetColorU32(readable(tint)));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 60, p.y + 2));
    ImGui::BeginGroup();
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", body.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos(ImVec2(p.x, std::max(ImGui::GetItemRectMax().y, p.y + 44) + 14));
    ImGui::Dummy(ImVec2(0, 0));
}

void step_theme(App& a) {
    const float gap = 20.f, w = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    const int acc = accent_index(a.cfg.accent.c_str());
    for (int t = 0; t < kThemeCount; ++t) {
        if (t) ImGui::SameLine(0, gap);
        ImGui::PushID(t);
        if (theme_preview("##tema", t, acc, t == theme_current(), ImVec2(w, std::min(250.f, w * 0.66f))) && t != theme_current())
            theme_choose(a, t);
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 10));
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(T("Vurgu rengi"));
    ImGui::PopFont();
    accent_swatches(a);
}

std::string gfx_sentence(bool ready, const GfxProbe& p) {
    if (!ready) return Ts("Ekran kartı ve Vulkan desteği denetleniyor. Bu birkaç saniye sürer.");
    if (p.ok() && !p.software)
        return Ts("Vulkan hazır: ") + p.device + ". " +
               Ts("Grafik motoru Otomatik kalır: Vulkan destekleyen sürümlerde Vulkan, diğerlerinde OpenGL kullanılır.");
    return Ts("Vulkan bu bilgisayarda kullanılamıyor, oyun OpenGL ile açılır. Ayrıntı: ") + gfx_probe_summary(p);
}

void step_hardware(App& a) {
    if (g_w.ramMb < 0) g_w.ramMb = total_ram_mb(), g_w.cpu = cpu_name();
    GfxProbe p;
    const bool ready = gfx_probe_ready(p);
    if (!ready) fx::wake_at(ImGui::GetTime() + 0.5);  // yoklama bitince sonuç görünsün (en çok birkaç saniye)
    info_row(Icon::Chip, T("Ekran kartı ve grafik motoru"), gfx_sentence(ready, p), ready && p.ok() ? kAccent : kSecond);
    info_row(Icon::Performance, T("İşlemci"), g_w.cpu.empty() ? Ts("Okunamadı") : g_w.cpu, kAccent);
    const int rec = suggested_xmx_mb(g_w.ramMb);
    char ram[160];
    if (g_w.ramMb > 0)
        std::snprintf(ram, sizeof(ram), "%.1f GB %s %d MB", static_cast<double>(g_w.ramMb) / 1024.0, T("toplam bellek. Minecraft için önerilen:"), rec);
    else
        std::snprintf(ram, sizeof(ram), "%s %d MB", T("Toplam bellek okunamadı. Güvenli varsayılan:"), rec);
    info_row(Icon::Mods, T("Bellek"), ram, kSecond);
    ImGui::Indent(60);
    const bool same = a.cfg.xmxMb == rec;
    const char* label = g_w.ramApplied ? T("Önerilen bellek uygulandı")
                        : same         ? T("Bellek zaten önerilen değerde")
                                       : T("Önerilen belleği tüm kategorilere uygula");
    ImGui::BeginDisabled(g_w.ramApplied || same);
    if (fx::button(label, ImVec2(0, 0), false, g_w.ramApplied || same ? Icon::Check : Icon::Download)) {
        a.cfg.xmxMb = rec;
        for (Category& k : a.cfg.categories) k.xmxMb = rec;
        g_w.ramApplied = true;
        a.add(config_save(a.cfg) ? "Bellek: " + std::to_string(rec) + " MB (tüm kategoriler)" : std::string("launcher.json yazılamadı"));
    }
    ImGui::EndDisabled();
    ImGui::Unindent(60);
}

struct Preset {
    const char* id;
    Icon        icon;
};
constexpr Preset kPresets[] = {{"pvp", Icon::Sword}, {"survival", Icon::Tree}, {"smp", Icon::Friends}};

const char* preset_desc(int i) {
    switch (i) {
    case 0: return T("Rekabetçi sunucular için. Kurulum profili HybridEngine 1.21.7 ile gelir.");
    case 1: return T("Tek oyunculu ve uzun oturumlar için ayrı oyun ve mod klasörü.");
    default: return T("Arkadaşlarla sunucu oyunu. LAN paylaşımı ve favori sunucular burada.");
    }
}

bool preset_card(const char* name, int i, bool selected, ImVec2 size) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(kPresets[i].id, size);
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImGuiID id = ImGui::GetItemID();
    const float h = fx::tween(id, hov ? 1.f : 0.f, 18.f), s = fx::tween(id + 1, selected ? 1.f : 0.f);
    const ImVec2 a(p0.x, p0.y - 3.f * h), b(p0.x + size.x, p0.y + size.y - 3.f * h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    fx::shadow(dl, a, b, 18.f, 0.2f + 0.8f * h);
    fx::glass(dl, a, b, 18.f, std::max(h * 0.5f, s), with_alpha(mix(kCard, kAccent, 0.12f * s), kLight ? 0.92f : 0.8f));
    if (s > 0.01f) dl->AddRect(a, b, ImGui::GetColorU32(with_alpha(kAccentInk, s)), 18.f, ImDrawFlags_None, 2.f);
    const ImVec2 ic(a.x + 46, a.y + 46);
    dl->AddCircleFilled(ic, 26.f, ImGui::GetColorU32(with_alpha(kAccent, 0.16f + 0.14f * s)));
    draw_icon(dl, kPresets[i].icon, ic, 28.f, ImGui::GetColorU32(kAccentInk));
    ImGui::PushFont(g_font.h2);
    dl->AddText(ImVec2(a.x + 20, a.y + 84), ImGui::GetColorU32(kText), name);
    ImGui::PopFont();
    const char* d = preset_desc(i);
    dl->AddText(nullptr, 0.f, ImVec2(a.x + 20, a.y + 116), ImGui::GetColorU32(kMuted), d, nullptr, size.x - 40);
    fx::focus_ring(dl, a, b, 18.f);
    return pressed;
}

void step_category(App& a) {
    if (g_w.category.empty()) g_w.category = a.cfg.activeCategory;
    const float gap = 16.f, w = (ImGui::GetContentRegionAvail().x - gap * 2) / 3.f;
    for (int i = 0; i < 3; ++i) {
        const Category* k = category_find(a.cfg, kPresets[i].id);
        if (i) ImGui::SameLine(0, gap);
        ImGui::BeginDisabled(!k);  // kullanıcı bu kategoriyi silmişse seçilemez
        if (preset_card(k ? k->name.c_str() : kPresets[i].id, i, k && g_w.category == k->id, ImVec2(w, 210)) && k) g_w.category = k->id;
        ImGui::EndDisabled();
    }
    ImGui::Dummy(ImVec2(0, 8));
    muted_wrapped(T("Her kategori kendi sürümünü, belleğini ve HUD seçimlerini saklar. Daha sonra Ana Ekran'daki kategori çubuğundan değiştirebilirsin."));
}

const char* step_title(int i) {
    switch (i) {
    case 0: return T("Hoş geldin. Önce görünümü seçelim");
    case 1: return T("Bilgisayarını tanıyalım");
    default: return T("Nasıl oynuyorsun?");
    }
}
const char* step_sub(int i) {
    switch (i) {
    case 0: return T("Karbon yüksek kontrastlı Pro Client görünümü, Sakin Gece daha yumuşak bir koyu tema. İstediğin zaman Ayarlar bölümünden değiştirebilirsin.");
    case 1: return T("Photon Pulse donanımını yerel olarak okur. Hiçbir bilgi bir sunucuya gönderilmez.");
    default: return T("Hazır bir kategori seç. Seçimin yalnızca hangi kategorinin etkin olacağını belirler, hiçbir şey silinmez.");
    }
}

} // namespace

void welcome_open(int step) {
    g_w.open = true, g_w.decided = true;
    g_w.step = g_w.from = std::clamp(step, 0, kSteps - 1);
    g_w.at = -1.0, g_w.category.clear(), g_w.ramApplied = false;
}

void welcome_draw(App& a) {
    if (!g_w.decided) g_w.decided = true, g_w.open = !a.cfg.onboarded;  // ilk açılış
    if (!g_w.open || a.watch.running() > 0) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##karsilama", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                             ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    fx::backdrop(dl, vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y));

    const float cw = std::min(860.f, vp->Size.x - 80.f), ch = std::min(620.f, vp->Size.y - 60.f);
    const ImVec2 c0(vp->Pos.x + (vp->Size.x - cw) * 0.5f, vp->Pos.y + (vp->Size.y - ch) * 0.5f), c1(c0.x + cw, c0.y + ch);
    fx::shadow(dl, c0, c1, 24.f, 1.f);
    fx::glass(dl, c0, c1, 24.f, 0.f);

    // Üst şerit: sihirbaz ikonu + adım çubuğu + "Adım n / 3"
    const float pad = 40.f;
    draw_icon(dl, Icon::Sparkle, ImVec2(c0.x + pad + 12, c0.y + pad + 6), 24.f, ImGui::GetColorU32(kAccentInk));
    step_dots(dl, ImVec2(c0.x + pad + 40, c0.y + pad + 2));
    char stepText[48];
    std::snprintf(stepText, sizeof(stepText), "%s %d / %d", T("Adım"), g_w.step + 1, kSteps);
    const ImVec2 st = ImGui::CalcTextSize(stepText);
    dl->AddText(ImVec2(c1.x - pad - st.x, c0.y + pad - 2), ImGui::GetColorU32(kMuted), stepText);

    // İçerik: adım değişince 150 ms solma + yön kayması
    const float ease = fx::progress(g_w.at, fx::kFade);
    const float dir = g_w.step > g_w.from ? 1.f : g_w.step < g_w.from ? -1.f : 0.f;
    const float dx = reduce_motion() ? 0.f : 12.f * dir * (1.f - ease);
    const float footH = 76.f;
    ImGui::SetCursorScreenPos(ImVec2(c0.x + pad + dx, c0.y + pad + 34));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::BeginChild("##adim", ImVec2(cw - pad * 2, ch - pad - 34 - footH), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(g_font.title);
    ImGui::TextUnformatted(step_title(g_w.step));
    ImGui::PopFont();
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", step_sub(g_w.step));
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 14));
    switch (g_w.step) {
    case 0: step_theme(a); break;
    case 1: step_hardware(a); break;
    default: step_category(a); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // Alt şerit: Atla (solda), Geri + İleri/Başla (sağda)
    const float by = c1.y - footH + 16;
    dl->AddLine(ImVec2(c0.x + pad, by - 16), ImVec2(c1.x - pad, by - 16), ImGui::GetColorU32(kBorder));
    ImGui::SetCursorScreenPos(ImVec2(c0.x + pad, by));
    if (fx::button(T("Atla"), ImVec2(0, 40), false)) finish(a, true);
    const bool last = g_w.step == kSteps - 1;
    const float nextW = 150.f, backW = 120.f;
    if (g_w.step > 0) {
        ImGui::SetCursorScreenPos(ImVec2(c1.x - pad - nextW - 12 - backW, by));
        if (fx::button(T("Geri"), ImVec2(backW, 40), false, Icon::None)) go(g_w.step - 1);
    }
    ImGui::SetCursorScreenPos(ImVec2(c1.x - pad - nextW, by));
    if (fx::button(last ? T("Başla") : T("İleri"), ImVec2(nextW, 40), true, last ? Icon::Play : Icon::ChevronRight)) {
        if (last) finish(a, false);
        else go(g_w.step + 1);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) finish(a, true);
    ImGui::End();
}

} // namespace hl
