// ui_chart.cpp — v5.1 kare süresi grafiği (ui_chart.h).
#include "ui_chart.h"

#include <cmath>
#include <cstdio>

#include "i18n.h"
#include "ui.h"

namespace hl::ui {

namespace {

ImU32 col(const ImVec4& c, float a = 1.f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * a)); }

// Catmull-Rom: p1 ile p2 arasında t (0..1) konumu; uç noktalarda komşu tekrarlanır.
float cr(float p0, float p1, float p2, float p3, float t) {
    const float t2 = t * t, t3 = t2 * t;
    return 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
}

void dashed(ImDrawList* dl, ImVec2 a, float x1, ImU32 c) {
    for (float x = a.x; x < x1; x += 10.f) dl->AddLine(ImVec2(x, a.y), ImVec2(std::min(x + 5.f, x1), a.y), c, 1.f);
}

void mmss(char* out, std::size_t n, int sec) { std::snprintf(out, n, "%d:%02d", sec / 60, sec % 60); }

} // namespace

void frametime_chart(const char* id, const std::vector<FramePoint>& all, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (size.x <= 0) size.x = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered();
    const ImVec2 p1(p0.x + size.x, p0.y + size.y);
    const float th = ImGui::GetTextLineHeight();
    const float left = 46.f, bottom = th + 10.f, top = 8.f;
    const ImVec2 g0(p0.x + left, p0.y + top), g1(p1.x - 8.f, p1.y - bottom);  // çizim alanı
    dl->AddRectFilled(p0, p1, col(kFrame, 0.35f), 14.f);
    if (all.size() < 2) {
        const char* msg = T("Kare süresi grafiği için oyunda Mod FPS Analizi açıkken en az birkaç saniye oyna.");
        const ImVec2 ts = ImGui::CalcTextSize(msg, nullptr, false, size.x - 40);
        dl->AddText(nullptr, 0.f, ImVec2(p0.x + (size.x - ts.x) * 0.5f, p0.y + (size.y - ts.y) * 0.5f), col(kMuted), msg, nullptr, size.x - 40);
        return;
    }
    const int maxN = std::max(2, static_cast<int>((g1.x - g0.x) / 3.f));
    const std::vector<FramePoint> pts = chart_downsample(all, maxN);
    const float ymax = chart_ymax(pts);
    const int n = static_cast<int>(pts.size());
    const float secPerPt = static_cast<float>(all.size()) / static_cast<float>(n);
    auto X = [&](float i) { return g0.x + (g1.x - g0.x) * i / static_cast<float>(n - 1); };
    auto Y = [&](float ms) { return g1.y - (g1.y - g0.y) * std::clamp(ms / ymax, 0.f, 1.f); };

    // Izgara: 0, 16,7 ve 33,3 ms (60 ve 30 FPS) kesikli referanslar + üst sınır etiketi.
    char buf[64];
    const float refs[] = {1000.f / 60.f, 1000.f / 30.f};
    for (float r : refs) {
        if (r >= ymax) continue;
        dashed(dl, ImVec2(g0.x, Y(r)), g1.x, col(kMuted, 0.45f));
        std::snprintf(buf, sizeof(buf), "%.1f", r);
        dl->AddText(ImVec2(p0.x + 8, Y(r) - th * 0.5f), col(kMuted), buf);
    }
    dl->AddLine(ImVec2(g0.x, g1.y), ImVec2(g1.x, g1.y), col(kBorder, 2.f), 1.f);
    std::snprintf(buf, sizeof(buf), "%.0f ms", ymax);
    dl->AddText(ImVec2(p0.x + 8, g0.y - 2), col(kMuted), buf);
    // Zaman ekseni: başlangıç, orta, son
    for (int k = 0; k < 3; ++k) {
        const float i = static_cast<float>(n - 1) * static_cast<float>(k) * 0.5f;
        mmss(buf, sizeof(buf), static_cast<int>(i * secPerPt));
        const float w = ImGui::CalcTextSize(buf).x;
        dl->AddText(ImVec2(std::clamp(X(i) - w * 0.5f, g0.x, g1.x - w), g1.y + 4), col(kMuted), buf);
    }

    // Ortalama eğrisi: Catmull-Rom ile alt bölümler (az noktada yumuşak, çok noktada zaten yoğun).
    const int sub = n < 120 ? 6 : n < 300 ? 3 : 1;
    std::vector<ImVec2> curve;
    curve.reserve(static_cast<std::size_t>(n * sub + 1));
    for (int i = 0; i < n - 1; ++i) {
        const float a0 = pts[static_cast<std::size_t>(std::max(0, i - 1))].avg, a1 = pts[static_cast<std::size_t>(i)].avg;
        const float a2 = pts[static_cast<std::size_t>(i + 1)].avg, a3 = pts[static_cast<std::size_t>(std::min(n - 1, i + 2))].avg;
        for (int s = 0; s < sub; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(sub);
            curve.emplace_back(X(static_cast<float>(i) + t), Y(std::max(0.f, cr(a0, a1, a2, a3, t))));
        }
    }
    curve.emplace_back(X(static_cast<float>(n - 1)), Y(pts.back().avg));
    dl->PushClipRect(g0, ImVec2(g1.x, g1.y + 1), true);
    // Alan dolgusu: her dilim dışbükey bir dörtgen; üstte vurgu, alta doğru saydamlaşır (köşe renkleriyle).
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const ImU32 cTop = col(kAccent, kLight ? 0.30f : 0.26f), cBot = col(kAccent, 0.02f);
    for (std::size_t i = 0; i + 1 < curve.size(); ++i) {
        const ImVec2 a = curve[i], b = curve[i + 1];
        dl->PrimReserve(6, 4);
        dl->PrimQuadUV(a, b, ImVec2(b.x, g1.y), ImVec2(a.x, g1.y), uv, uv, uv, uv, cTop);
        ImDrawVert* v = dl->_VtxWritePtr - 4;
        v[2].col = v[3].col = cBot;
    }
    // En kötü kare süreleri: ikincil vurgu, ince
    std::vector<ImVec2> worst;
    worst.reserve(pts.size());
    for (int i = 0; i < n; ++i) worst.emplace_back(X(static_cast<float>(i)), Y(pts[static_cast<std::size_t>(i)].worst));
    dl->AddPolyline(worst.data(), static_cast<int>(worst.size()), col(kSecond, 0.75f), ImDrawFlags_None, 1.2f);
    dl->AddPolyline(curve.data(), static_cast<int>(curve.size()), col(kLight ? kAccentInk : kAccentHi), ImDrawFlags_None, 2.f);
    dl->PopClipRect();

    // Fare: en yakın nokta, dikey çizgi, iki nokta ve değerler
    if (hov) {
        const float mx = ImGui::GetIO().MousePos.x;
        const int i = std::clamp(static_cast<int>(std::lround((mx - g0.x) / (g1.x - g0.x) * static_cast<float>(n - 1))), 0, n - 1);
        const FramePoint& p = pts[static_cast<std::size_t>(i)];
        const float x = X(static_cast<float>(i));
        dl->AddLine(ImVec2(x, g0.y), ImVec2(x, g1.y), col(kText, 0.25f), 1.f);
        dl->AddCircleFilled(ImVec2(x, Y(p.avg)), 4.f, col(kLight ? kAccentInk : kAccentHi));
        dl->AddCircleFilled(ImVec2(x, Y(p.worst)), 3.f, col(kSecond));
        char t[16];
        mmss(t, sizeof(t), static_cast<int>(static_cast<float>(i) * secPerPt));
        ImGui::SetTooltip("%s\n%s %.1f ms (%.0f FPS)\n%s %.1f ms", t, T("Ortalama:"), p.avg, p.avg > 0 ? 1000.f / p.avg : 0.f, T("En kötü kare:"), p.worst);
    }
}

} // namespace hl::ui
