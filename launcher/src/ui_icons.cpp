// ui_icons.cpp — vektör ikon çizimleri (ui_icons.h). Koordinatlar 24x24 ızgarada; (12,12) ikonun ortası.
#include "ui_icons.h"

#include <cmath>
#include <initializer_list>

namespace hl::ui {

namespace {

constexpr float kPi = 3.14159265f;

// 24'lük ızgaradan ekrana dönüştürücü + kısa çizim yardımcıları.
struct Pen {
    ImDrawList* dl;
    ImVec2 o;  // ızgaranın sol üstü (ekran)
    float k;   // ölçek: px / ızgara birimi
    ImU32 col;
    float w;   // çizgi kalınlığı (px)

    ImVec2 p(float x, float y) const { return ImVec2(o.x + x * k, o.y + y * k); }
    void line(float x0, float y0, float x1, float y1) const { dl->AddLine(p(x0, y0), p(x1, y1), col, w); }
    void poly(std::initializer_list<ImVec2> pts, bool closed) const {
        for (const ImVec2& q : pts) dl->PathLineTo(p(q.x, q.y));
        dl->PathStroke(col, closed ? ImDrawFlags_Closed : ImDrawFlags_None, w);
    }
    void circle(float x, float y, float r) const { dl->AddCircle(p(x, y), r * k, col, 0, w); }
    void dot(float x, float y, float r) const { dl->AddCircleFilled(p(x, y), r * k, col); }
    void rect(float x0, float y0, float x1, float y1, float rr) const {
        dl->AddRect(p(x0, y0), p(x1, y1), col, rr * k, ImDrawFlags_None, w);
    }
    void arc(float x, float y, float r, float a0, float a1) const {
        dl->PathArcTo(p(x, y), r * k, a0, a1);
        dl->PathStroke(col, ImDrawFlags_None, w);
    }
    void cubic(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) const {
        dl->AddBezierCubic(p(x0, y0), p(x1, y1), p(x2, y2), p(x3, y3), col, w);
    }
    // Uzunlamasına kapsül (zincir halkası): merkez, yarım uzunluk, yarıçap, açı.
    void capsule(float cx, float cy, float half, float r, float ang) const {
        const float ux = std::cos(ang), uy = std::sin(ang);
        dl->PathArcTo(p(cx + ux * half, cy + uy * half), r * k, ang - kPi / 2, ang + kPi / 2);
        dl->PathArcTo(p(cx - ux * half, cy - uy * half), r * k, ang + kPi / 2, ang + kPi * 1.5f);
        dl->PathStroke(col, ImDrawFlags_Closed, w);
    }
};

void gear(const Pen& g) {
    constexpr int n = 48;  // 8 diş x 6 nokta
    for (int i = 0; i < n; ++i) {
        const float a = (static_cast<float>(i) + 0.5f) * 2 * kPi / n;
        const int ph = i % 6;
        const float r = (ph == 1 || ph == 2 || ph == 3) ? 9.8f : 7.6f;
        g.dl->PathLineTo(g.p(12 + std::cos(a) * r, 12 + std::sin(a) * r));
    }
    g.dl->PathStroke(g.col, ImDrawFlags_Closed, g.w);
    g.circle(12, 12, 3.1f);
}

void refresh(const Pen& g) {
    const float a0 = -kPi * 0.30f, a1 = a0 + kPi * 1.62f, r = 7.6f;
    g.arc(12, 12, r, a0, a1);
    // Ok ucu: yayın bitişinde teğet yönünde
    const ImVec2 e(12 + std::cos(a1) * r, 12 + std::sin(a1) * r);
    const ImVec2 t(-std::sin(a1), std::cos(a1)), nrm(std::cos(a1), std::sin(a1));
    const float L = 3.6f;
    g.poly({ImVec2(e.x - t.x * L + nrm.x * L, e.y - t.y * L + nrm.y * L), e,
            ImVec2(e.x - t.x * L - nrm.x * L, e.y - t.y * L - nrm.y * L)},
           false);
}

} // namespace

void draw_icon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 col, float thick) {
    const float k = size / 24.f;
    const Pen g{dl, ImVec2(center.x - size * 0.5f, center.y - size * 0.5f), k, col, std::fmax(1.f, thick * k)};
    switch (icon) {
    case Icon::Home:
        g.poly({ImVec2(3, 11.2f), ImVec2(12, 3.6f), ImVec2(21, 11.2f)}, false);
        g.poly({ImVec2(5.6f, 9.4f), ImVec2(5.6f, 20.4f), ImVec2(18.4f, 20.4f), ImVec2(18.4f, 9.4f)}, false);
        g.poly({ImVec2(10, 20.4f), ImVec2(10, 14.5f), ImVec2(14, 14.5f), ImVec2(14, 20.4f)}, false);
        break;
    case Icon::Play:
        dl->AddTriangleFilled(g.p(8, 4.8f), g.p(19.5f, 12), g.p(8, 19.2f), col);
        break;
    case Icon::Mods:  // izometrik küp
        g.poly({ImVec2(12, 2.6f), ImVec2(20.4f, 7.3f), ImVec2(20.4f, 16.7f), ImVec2(12, 21.4f), ImVec2(3.6f, 16.7f),
                ImVec2(3.6f, 7.3f)},
               true);
        g.poly({ImVec2(3.6f, 7.3f), ImVec2(12, 12), ImVec2(20.4f, 7.3f)}, false);
        g.line(12, 12, 12, 21.4f);
        break;
    case Icon::Appearance:  // tişört
        g.poly({ImVec2(8.6f, 3.6f), ImVec2(3, 6.8f), ImVec2(5, 11.4f), ImVec2(7.2f, 10.4f), ImVec2(7.2f, 20.4f),
                ImVec2(16.8f, 20.4f), ImVec2(16.8f, 10.4f), ImVec2(19, 11.4f), ImVec2(21, 6.8f), ImVec2(15.4f, 3.6f)},
               false);
        g.cubic(15.4f, 3.6f, 14.6f, 6.6f, 9.4f, 6.6f, 8.6f, 3.6f);
        break;
    case Icon::Friends:
        g.circle(9, 8.2f, 3.4f);
        g.cubic(2.8f, 20.4f, 2.8f, 13.6f, 15.2f, 13.6f, 15.2f, 20.4f);
        g.arc(16.6f, 8.6f, 2.8f, -kPi * 0.62f, kPi * 0.62f);
        g.cubic(16.4f, 13.8f, 19.4f, 13.8f, 21.2f, 15.6f, 21.2f, 19.4f);
        break;
    case Icon::Settings: gear(g); break;
    case Icon::Account:
        g.circle(12, 8, 4.2f);
        g.cubic(4, 21, 4, 14.4f, 20, 14.4f, 20, 21);
        break;
    case Icon::Performance: {  // gösterge
        g.arc(12, 14, 9, kPi * 0.82f, kPi * 2.18f);
        const float a = kPi * 1.70f;
        g.line(12, 14, 12 + std::cos(a) * 6.4f, 14 + std::sin(a) * 6.4f);
        g.dot(12, 14, 1.7f);
        break;
    }
    case Icon::Search:
        g.circle(10.4f, 10.4f, 6.2f);
        g.line(15, 15, 20.6f, 20.6f);
        break;
    case Icon::Download:
        g.line(12, 3.6f, 12, 15);
        g.poly({ImVec2(7.2f, 10.4f), ImVec2(12, 15.2f), ImVec2(16.8f, 10.4f)}, false);
        g.poly({ImVec2(4, 15.6f), ImVec2(4, 20.4f), ImVec2(20, 20.4f), ImVec2(20, 15.6f)}, false);
        break;
    case Icon::Refresh: refresh(g); break;
    case Icon::Copy:
        g.rect(8.4f, 8.4f, 20.2f, 20.2f, 2.2f);
        g.poly({ImVec2(15.6f, 8.4f), ImVec2(15.6f, 3.8f), ImVec2(3.8f, 3.8f), ImVec2(3.8f, 15.6f), ImVec2(8.4f, 15.6f)},
               false);
        break;
    case Icon::Paste:
        g.rect(5, 5, 19, 21, 2.2f);
        dl->AddRectFilled(g.p(8.6f, 3), g.p(15.4f, 7.2f), col, 1.4f * k);
        g.line(8.6f, 12, 15.4f, 12);
        g.line(8.6f, 16, 13, 16);
        break;
    case Icon::Check: g.poly({ImVec2(4.6f, 12.6f), ImVec2(9.6f, 17.4f), ImVec2(19.6f, 6.6f)}, false); break;
    case Icon::Close:
        g.line(6.2f, 6.2f, 17.8f, 17.8f);
        g.line(17.8f, 6.2f, 6.2f, 17.8f);
        break;
    case Icon::Warning:
        g.poly({ImVec2(12, 3.4f), ImVec2(21.2f, 19.8f), ImVec2(2.8f, 19.8f)}, true);
        g.line(12, 9.4f, 12, 14);
        g.dot(12, 16.9f, 1.2f);
        break;
    case Icon::Shield:
        g.poly({ImVec2(4, 11), ImVec2(4, 5.8f), ImVec2(12, 2.8f), ImVec2(20, 5.8f), ImVec2(20, 11)}, false);
        g.cubic(20, 11, 20, 16.2f, 16.4f, 19.6f, 12, 21.2f);
        g.cubic(12, 21.2f, 7.6f, 19.6f, 4, 16.2f, 4, 11);
        g.poly({ImVec2(8.4f, 12), ImVec2(11, 14.6f), ImVec2(15.6f, 9.6f)}, false);
        break;
    case Icon::Lock:
        g.rect(5, 10.6f, 19, 20.6f, 2.2f);
        g.arc(12, 10.6f, 4.4f, kPi, kPi * 2);
        g.dot(12, 15.6f, 1.4f);
        break;
    case Icon::Folder:
        g.poly({ImVec2(3, 5.6f), ImVec2(9.2f, 5.6f), ImVec2(11.2f, 8.2f), ImVec2(21, 8.2f), ImVec2(21, 19.4f),
                ImVec2(3, 19.4f)},
               true);
        break;
    case Icon::Link:
        g.capsule(8.6f, 15.4f, 2.4f, 3.6f, -kPi / 4);
        g.capsule(15.4f, 8.6f, 2.4f, 3.6f, -kPi / 4);
        break;
    case Icon::Globe:
        g.circle(12, 12, 9);
        dl->AddEllipse(g.p(12, 12), ImVec2(4 * k, 9 * k), col, 0, 0, g.w);
        g.line(3, 12, 21, 12);
        break;
    case Icon::Plus:
        g.line(12, 5, 12, 19);
        g.line(5, 12, 19, 12);
        break;
    case Icon::Minus: g.line(5, 12, 19, 12); break;
    case Icon::ChevronDown: g.poly({ImVec2(6, 9), ImVec2(12, 15), ImVec2(18, 9)}, false); break;
    case Icon::ChevronRight: g.poly({ImVec2(9, 6), ImVec2(15, 12), ImVec2(9, 18)}, false); break;
    case Icon::Catalog:  // üst üste üç kart (öndeki tam, arkadakiler yalnızca üst kenar)
        g.rect(3.6f, 9.6f, 20.4f, 20.4f, 2.2f);
        g.poly({ImVec2(5.6f, 9.6f), ImVec2(5.6f, 6.6f), ImVec2(18.4f, 6.6f), ImVec2(18.4f, 9.6f)}, false);
        g.poly({ImVec2(7.6f, 6.6f), ImVec2(7.6f, 3.6f), ImVec2(16.4f, 3.6f), ImVec2(16.4f, 6.6f)}, false);
        g.line(7.6f, 15, 16.4f, 15);
        break;
    case Icon::None:
    case Icon::Count: break;
    }
}

void icon_inline(Icon icon, ImU32 col, float size) {
    const float h = ImGui::GetTextLineHeight();
    if (size <= 0) size = h;
    if (!col) col = ImGui::GetColorU32(ImGuiCol_Text);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(size, h));
    draw_icon(ImGui::GetWindowDrawList(), icon, ImVec2(p.x + size * 0.5f, p.y + h * 0.5f), size, col);
}

} // namespace hl::ui
