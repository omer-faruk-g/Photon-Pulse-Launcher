// ui_fx.cpp — v3.6 efektleri (ui_fx.h): zemin, gölge, cam, tween'ler, animasyonlu butonlar.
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

// Merkezden kenara saydamlaşan dolu daire (radyal degrade, tek üçgen yelpazesi).
void radial(ImDrawList* dl, ImVec2 c, float r, ImU32 inner, ImU32 outer) {
    constexpr int n = 64;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(n * 3, n + 1);
    const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    dl->PrimWriteVtx(c, uv, inner);
    for (int i = 0; i < n; ++i) {
        const float a = static_cast<float>(i) * 2.f * 3.14159265f / n;
        dl->PrimWriteVtx(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r), uv, outer);
    }
    for (int i = 0; i < n; ++i) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % n));
    }
}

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

void backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    dl->AddRectFilled(a, b, col(kBg));
    const float w = b.x - a.x, h = b.y - a.y, r = std::max(w, h);
    // Sağ üstte vurgu parıltısı, sol altta daha soğuk ve sönük ikinci parıltı.
    radial(dl, ImVec2(a.x + w * 0.86f, a.y - h * 0.08f), r * 0.62f, col(kAccent, 0.13f), col(kAccent, 0.f));
    const ImVec4 cool = mix(kAccent, ImVec4(0.35f, 0.38f, 0.55f, 1), 0.55f);
    radial(dl, ImVec2(a.x + w * 0.12f, a.y + h * 1.05f), r * 0.55f, col(cool, 0.08f), col(cool, 0.f));
}

void shadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float lift) {
    // Dış halkalar: iç kısım karartılmaz (cam panelin içi temiz kalır), kenardan dışa doğru yumuşak sönüm.
    constexpr int kLayers = 6;
    const float dy = 3.f + 3.f * lift;
    for (int i = 1; i <= kLayers; ++i) {
        const float e = static_cast<float>(i) * (2.2f + 0.8f * lift);
        const float alpha = 0.20f * (1.f - static_cast<float>(i - 1) / kLayers) * (1.f - 0.5f * static_cast<float>(i) / kLayers);
        dl->AddRect(ImVec2(a.x - e, a.y - e + dy), ImVec2(b.x + e, b.y + e + dy), IM_COL32(0, 0, 0, static_cast<int>(alpha * 255)),
                    rounding + e, ImDrawFlags_None, 2.6f + 0.6f * lift);
    }
}

void glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float glow, ImVec4 fill) {
    if (fill.w < 0) fill = kCard;
    dl->AddRectFilled(a, b, col(fill), rounding);
    // Üst kenarda ışık çizgisi: camın kenarına vuran ışık izlenimi.
    dl->AddLine(ImVec2(a.x + rounding, a.y + 0.5f), ImVec2(b.x - rounding, a.y + 0.5f), IM_COL32(255, 255, 255, 18), 1.f);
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
    const float h = tween(id, hov ? 1.f : 0.f);
    const float press = tween(id + 1, held ? 1.f : 0.f, 24.f);
    const float s = 1.f + 0.025f * h - 0.03f * press;
    const ImVec2 c(p.x + size.x * 0.5f, p.y + size.y * 0.5f), half(size.x * 0.5f * s, size.y * 0.5f * s);
    const ImVec2 a(c.x - half.x, c.y - half.y), b(c.x + half.x, c.y + half.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = st.FrameRounding;
    if (accent) {
        if (h > 0.01f) shadow(dl, a, b, rr, h);
        dl->AddRectFilled(a, b, col(mix(kAccent, kAccentHi, h)), rr);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, static_cast<int>(20 + 30 * h)), rr);
    } else {
        dl->AddRectFilled(a, b, col(lighten(kFrame, 0.02f + 0.04f * h)), rr);
        dl->AddRect(a, b, col(mix(kBorder, with_alpha(kAccent, 0.6f), h)), rr);
    }
    const ImU32 tc = accent ? col(ImVec4(1, 1, 1, 1)) : col(mix(kText, ImVec4(1, 1, 1, 1), h));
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
    const float rr = 12.f;

    // Vurgu renginde yumuşak hale (hover'da güçlenir) + gölge.
    shadow(dl, a, b, rr, 0.4f + 0.6f * h);
    for (int i = 1; i <= 4; ++i) {
        const float e = static_cast<float>(i) * 3.f;
        dl->AddRect(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), col(kAccent, (0.05f + 0.10f * h) / static_cast<float>(i)),
                    rr + e, ImDrawFlags_None, 3.f);
    }
    // Degrade dolgu: soldan sağa koyu vurgu -> açık vurgu.
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, IM_COL32_WHITE, rr);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, b, col(mix(kAccentLo, kAccent, h * 0.5f)),
                                                  col(mix(kAccentHi, ImVec4(1, 1, 1, 1), 0.08f * h)));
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
    const ImU32 tc = col(ImVec4(1, 1, 1, 1));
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
    glass(dl, p, ImVec2(p.x + total, p.y + h), 10.f, 0.f, kSide);
    float x = p.x + pad, selX = x, selW = w[0];
    for (int i = 0; i < n; ++i) {
        if (i == sel) selX = x, selW = w[i];
        x += w[i];
    }
    const float ax = tween(ImGui::GetID("##x"), selX, 16.f), aw = tween(ImGui::GetID("##w"), selW, 16.f);
    dl->AddRectFilled(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), col(kAccent, 0.22f), 7.f);
    dl->AddRect(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), col(kAccent, 0.55f), 7.f);
    const int before = sel;
    x = p.x + pad;
    for (int i = 0; i < n; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + pad));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##s", ImVec2(w[i], h - pad * 2))) sel = i;
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImU32 c = col(i == sel ? kText : hov ? mix(kMuted, kText, 0.6f) : kMuted);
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
    if (sel > 0.01f) {
        dl->AddCircle(c, r + 4.f, col(kText, 0.9f * sel), 0, 1.6f);
        draw_icon(dl, Icon::Check, c, d * 0.55f, col(ImVec4(1, 1, 1, sel)), 2.4f);
    }
    return pressed;
}

} // namespace hl::ui::fx
