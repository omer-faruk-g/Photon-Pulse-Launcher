// ui_fx.cpp — v3.6/v5.1 efektleri (ui_fx.h): gölge, cam, tween'ler, süreli geçişler, odak halkası, animasyonlu butonlar.
// Zemin ve buzlu cam dokusu ui_backdrop.cpp'de.
#include "ui_fx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "imgui_internal.h"  // ShadeVertsLinearColorGradientKeepAlpha (degrade dolgu)
#include "ui.h"

namespace hl::ui::fx {

namespace {

struct TweenState {
    float v = 0;
    int frame = -1;
};
std::unordered_map<ImGuiID, TweenState> g_tw;
bool   g_anim = false;
bool   g_paused = false;
bool   g_focused = true;
double g_wake = 1e30;

ImU32 col(const ImVec4& c, float a = 1.f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * a)); }

const char* label_end(const char* s) {
    const char* e = std::strstr(s, "##");
    return e ? e : s + std::strlen(s);
}

} // namespace

void begin_frame() {
    g_anim = false;
    g_wake = 1e30;
    // Uzun süredir dokunulmayan tween'leri temizle (sayfa değişince kimlikler birikmesin).
    const int f = ImGui::GetFrameCount();
    if (f % 600 == 0)
        for (auto it = g_tw.begin(); it != g_tw.end();) it = f - it->second.frame > 600 ? g_tw.erase(it) : std::next(it);
}
bool   animating() { return g_anim && !g_paused; }
double wake_in() { return g_paused ? 1e30 : g_wake - ImGui::GetTime(); }
void   wake_at(double t) { g_wake = std::min(g_wake, t); }
void   set_paused(bool p) { g_paused = p; }
bool   paused() { return g_paused; }
void   set_focused(bool f) { g_focused = f; }

float ease_out(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}

float tween(ImGuiID id, float target, float speed) {
    const int f = ImGui::GetFrameCount();
    auto [it, fresh] = g_tw.try_emplace(id);
    TweenState& s = it->second;
    if (fresh || g_paused || f - s.frame > 2) {  // ilk görünüş / duraklatma / uzun aradan sonra: doğrudan hedef
        s.v = target;
    } else if (s.frame != f) {
        // Uzun bir bekleyişten sonraki ilk karede dt büyük olur: animasyon atlanmasın diye en fazla 1/30 s.
        const float dt = std::min(ImGui::GetIO().DeltaTime, 1.f / 30.f);
        s.v += (target - s.v) * (1.f - std::exp(-speed * dt));
        if (std::fabs(target - s.v) < 0.002f) s.v = target;
    }
    s.frame = f;
    if (s.v != target) g_anim = true;
    return s.v;
}
float tween(const char* key, float target, float speed) { return tween(ImGui::GetID(key), target, speed); }

float progress(double at, float seconds) {
    if (g_paused || at < 0) return 1.f;
    const double now = ImGui::GetTime();
    const float t = static_cast<float>((now - at) / seconds);
    if (t >= 1.f) return 1.f;
    wake_at(now);  // geçiş sürerken her kare çizilir
    return ease_out(std::max(0.f, t));
}

void focus_ring(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!g.NavCursorVisible || g.NavId == 0 || g.NavId != ImGui::GetItemID()) return;
    dl->AddRect(ImVec2(a.x - 3, a.y - 3), ImVec2(b.x + 3, b.y + 3), col(kAccentInk), rounding + 3, ImDrawFlags_None, 2.f);
}

void shadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float lift) {
    // Dış halkalar: iç kısım karartılmaz (cam panelin içi temiz kalır), kenardan dışa doğru yumuşak sönüm.
    constexpr int kLayers = 6;
    const float dy = 3.f + 3.f * lift;
    for (int i = 1; i <= kLayers; ++i) {
        const float e = static_cast<float>(i) * (2.2f + 0.8f * lift);
        const float alpha = kShadow.w * (1.f - static_cast<float>(i - 1) / kLayers) * (1.f - 0.5f * static_cast<float>(i) / kLayers);
        dl->AddRect(ImVec2(a.x - e, a.y - e + dy), ImVec2(b.x + e, b.y + e + dy), col(with_alpha(kShadow, alpha)),
                    rounding + e, ImDrawFlags_None, 2.6f + 0.6f * lift);
    }
}

void glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float glow, ImVec4 fill) {
    if (fill.w < 0) {
        fill = kCard;
        frost(dl, a, b, rounding);  // v5.1 buzlu cam: kartın altındaki zeminin bulanık kopyası
    }
    dl->AddRectFilled(a, b, col(fill), rounding);
    // Üst kenarda ışık çizgisi: camın kenarına vuran ışık izlenimi.
    dl->AddLine(ImVec2(a.x + rounding, a.y + 0.5f), ImVec2(b.x - rounding, a.y + 0.5f), col(kHighlight), 1.f);
    const ImVec4 border = mix(kBorder, with_alpha(kAccent, 0.55f), glow);
    dl->AddRect(a, b, col(border), rounding, ImDrawFlags_None, 1.f);
}

bool button(const char* label, ImVec2 size, bool accent, Icon icon) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const char* end = label_end(label);
    const ImVec2 ts = ImGui::CalcTextSize(label, end);
    const float iconW = icon == Icon::None ? 0.f : ts.y + (ts.x > 0 ? st.ItemInnerSpacing.x : 0.f);
    if (size.x <= 0) size.x = size.x < 0 ? ImGui::GetContentRegionAvail().x + size.x : ts.x + iconW + st.FramePadding.x * 2;
    if (size.y <= 0) size.y = ts.y + st.FramePadding.y * 2;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size);
    const bool disabled = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
    const bool hov = ImGui::IsItemHovered() && !disabled, held = ImGui::IsItemActive();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImGuiID id = ImGui::GetItemID();
    const float h = tween(id, hov ? 1.f : 0.f, 18.f);
    const float press = tween(id + 1, held ? 1.f : 0.f, 24.f);
    // v5.1 hover yükselmesi: 2 px yukarı + daha geniş gölge; basınca yerine iner ve %2 küçülür.
    const float s = 1.f - 0.02f * press, lift = 2.f * h * (1.f - press);
    const ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f - lift), half(size.x * 0.5f * s, size.y * 0.5f * s);
    const ImVec2 a(c.x - half.x, c.y - half.y), b(c.x + half.x, c.y + half.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = st.FrameRounding;
    if (h > 0.01f || accent) shadow(dl, a, b, rr, accent ? 0.3f + 0.7f * h : h * 0.7f);
    if (accent) {
        dl->AddRectFilled(a, b, col(mix(kAccent, kAccentHi, h)), rr);
        dl->AddRect(a, b, col(with_alpha(kHighlight, kHighlight.w * (1.f + 1.5f * h))), rr);
    } else {
        dl->AddRectFilled(a, b, col(lighten(kFrame, 0.02f + 0.04f * h)), rr);
        dl->AddRect(a, b, col(mix(kBorder, with_alpha(kAccentInk, 0.6f), h)), rr);
    }
    focus_ring(dl, a, b, rr);
    const ImU32 tc = accent ? col(kOnAccent) : col(kText);
    const float contentW = ts.x + iconW;
    float x = c.x - contentW * 0.5f;
    if (icon != Icon::None) {
        draw_icon(dl, icon, ImVec2(x + ts.y * 0.5f, c.y), ts.y * 0.92f, tc);
        x += iconW;
    }
    if (end != label) dl->AddText(ImVec2(x, c.y - ts.y * 0.5f), tc, label, end);
    return pressed;
}

bool play_button(const char* label, ImVec2 size) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size);
    const bool disabled = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
    const bool hov = ImGui::IsItemHovered() && !disabled, held = ImGui::IsItemActive();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImGuiID id = ImGui::GetItemID();
    const float h = tween(id, hov ? 1.f : 0.f, 10.f);
    const float press = tween(id + 1, held ? 1.f : 0.f, 24.f);
    const float s = 1.f + 0.02f * h - 0.035f * press;
    const ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f), half(size.x * 0.5f * s, size.y * 0.5f * s);
    const ImVec2 a(c.x - half.x, c.y - half.y), b(c.x + half.x, c.y + half.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = 10.f;

    // Vurgu renginde yumuşak hale (hover'da güçlenir) + gölge.
    shadow(dl, a, b, rr, 0.4f + 0.6f * h);
    for (int i = 1; i <= 4; ++i) {
        const float e = static_cast<float>(i) * 3.f;
        dl->AddRect(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), col(kAccent, (0.05f + 0.10f * h) / static_cast<float>(i)),
                    rr + e, ImDrawFlags_None, 3.f);
    }
    // v6.3 degrade dolgu: soldan sağa vurgu -> vurgu bitişi (Aurora: zümrüt -> camgöbeği), hover'da hafif aydınlanır.
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, IM_COL32_WHITE, rr);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, b, col(mix(kAccent, ImVec4(1, 1, 1, 1), 0.06f * h)),
                                                  col(mix(kAccent2, ImVec4(1, 1, 1, 1), 0.10f * h)));
    // Işık geçişi: eğik parlak şerit düğmenin üzerinden geçer (odakta 6 s'de bir, hover'da 2 s'de bir). Arka plandaki
    // ya da duraklatılmış launcher için hiç kare istenmez.
    if (!paused() && g_focused && !disabled) {
        const double now = ImGui::GetTime(), period = hov ? 2.0 : 6.0, dur = 0.95;
        const double ph = std::fmod(now, period);
        if (ph < dur) {
            const float t = ease_out(static_cast<float>(ph / dur)), bw = size.y * 0.9f;
            const float x = a.x - bw * 2 + (b.x - a.x + bw * 3) * t;
            dl->PushClipRect(ImVec2(a.x + 2, a.y), ImVec2(b.x - 2, b.y), true);
            for (int i = 0; i < 3; ++i) {  // üç şerit: yumuşak kenarlı ışık
                const float w = bw * (1.f - 0.3f * static_cast<float>(i)), x0 = x + (bw - w) * 0.5f;
                const ImU32 lc = IM_COL32(255, 255, 255, 14 + 10 * i);
                dl->AddQuadFilled(ImVec2(x0 + w * 0.35f, a.y), ImVec2(x0 + w * 0.35f + w, a.y), ImVec2(x0 + w - w * 0.35f, b.y),
                                  ImVec2(x0 - w * 0.35f, b.y), lc);
            }
            dl->PopClipRect();
            g_anim = true;
        } else {
            wake_at(now - ph + period);
        }
    }
    dl->AddRect(a, b, IM_COL32(255, 255, 255, static_cast<int>(36 + 40 * h)), rr, ImDrawFlags_None, 1.f);
    // Metin + oynat ikonu
    const char* end = label_end(label);
    const ImVec2 ts = ImGui::CalcTextSize(label, end);
    const float iw = ts.y * 0.8f, gap = 10.f, total = iw + gap + ts.x;
    const ImU32 tc = col(kOnAccent);
    focus_ring(dl, a, b, rr);
    draw_icon(dl, Icon::Play, ImVec2(c.x - total * 0.5f + iw * 0.5f, c.y), iw, tc);
    dl->AddText(ImVec2(c.x - total * 0.5f + iw + gap, c.y - ts.y * 0.5f), tc, label, end);
    return pressed;
}

bool segmented(const char* id, const char* const* labels, const Icon* icons, int n, int& sel) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = 40.f, pad = 4.f, icon = icons ? 16.f : 0.f, lead = icons ? 18.f + icon + 8.f : 18.f;
    float total = pad * 2;
    std::vector<float> w(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) total += w[i] = lead + ImGui::CalcTextSize(labels[i]).x + 18.f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    glass(dl, p, ImVec2(p.x + total, p.y + h), h * 0.5f, 0.f, kSide);  // v5.1: tam yuvarlak hap
    float x = p.x + pad, selX = x, selW = w[0];
    for (int i = 0; i < n; ++i) {
        if (i == sel) selX = x, selW = w[i];
        x += w[i];
    }
    const float ax = tween(ImGui::GetID("##x"), selX, 16.f), aw = tween(ImGui::GetID("##w"), selW, 16.f);
    const float pr = (h - pad * 2) * 0.5f;
    dl->AddRectFilled(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), col(kAccent, kLight ? 0.26f : 0.22f), pr);
    dl->AddRect(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), col(kAccent, 0.55f), pr);
    const int before = sel;
    x = p.x + pad;
    for (int i = 0; i < n; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + pad));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##s", ImVec2(w[i], h - pad * 2))) sel = i;
        focus_ring(dl, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), h * 0.5f - pad);
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImU32 c = col(i == sel ? (kLight ? kAccentInk : kText) : hov ? mix(kMuted, kText, 0.6f) : kMuted);
        const float cy = p.y + h * 0.5f;
        if (icons) draw_icon(dl, icons[i], ImVec2(x + 18 + icon * 0.5f, cy), icon, c);
        dl->AddText(ImVec2(x + lead, cy - ImGui::GetTextLineHeight() * 0.5f), c, labels[i]);
        x += w[i];
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + ImGui::GetStyle().ItemSpacing.y + 8));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return sel != before;
}

bool swatch(const char* id, ImVec4 color, bool selected, float d) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float pad = 6.f;
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(d + pad * 2, d + pad * 2));
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float h = tween(ImGui::GetItemID(), hov ? 1.f : 0.f);
    const float sel = tween(ImGui::GetItemID() + 1, selected ? 1.f : 0.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + pad + d * 0.5f, p.y + pad + d * 0.5f);
    const float r = d * 0.5f * (1.f + 0.06f * h);
    for (int i = 1; i <= 3; ++i)
        dl->AddCircle(c, r + static_cast<float>(i) * 2.f, col(color, (0.10f + 0.12f * h) / static_cast<float>(i)), 0, 2.5f);
    dl->AddCircleFilled(c, r, col(color));
    focus_ring(dl, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), r);
    if (sel > 0.01f) {
        dl->AddCircle(c, r + 4.f, col(kText, 0.9f * sel), 0, 1.6f);
        const ImVec4 on = contrast(ImVec4(1, 1, 1, 1), color) >= contrast(hex_color(0x181A20), color) ? ImVec4(1, 1, 1, 1) : hex_color(0x181A20);
        draw_icon(dl, Icon::Check, c, d * 0.55f, col(with_alpha(on, sel)), 2.4f);
    }
    return pressed;
}

} // namespace hl::ui::fx
