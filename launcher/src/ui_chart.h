// ui_chart.h — v5.1 kare süresi grafiği (Performans > Mod FPS Analizi): ortalama kare süresi yumuşak eğri (Catmull-Rom)
// ve altında hafif alan dolgusu, en kötü kare süreleri ikincil vurgu renginde ince çizgi, 16,7 / 33,3 ms referansları ve
// fareyle okunan değerler. Grafik sabittir: çizmek için sürekli kare gerekmez (yalnızca fare hareketinde yeniden çizilir).
#pragma once
#include <algorithm>
#include <vector>

#include "benchcard.h"
#include "imgui.h"

namespace hl::ui {

// Ekrana sığdırma: `maxN`den çok nokta varsa kovalara böler (kova ortalaması, kovadaki en kötü değer). Saf hesap.
inline std::vector<FramePoint> chart_downsample(const std::vector<FramePoint>& in, int maxN) {
    if (maxN < 2 || static_cast<int>(in.size()) <= maxN) return in;
    std::vector<FramePoint> out;
    out.reserve(static_cast<std::size_t>(maxN));
    const double step = static_cast<double>(in.size()) / maxN;
    for (int i = 0; i < maxN; ++i) {
        const std::size_t b = static_cast<std::size_t>(i * step), e = std::min(in.size(), static_cast<std::size_t>((i + 1) * step));
        FramePoint p;
        float sum = 0;
        for (std::size_t k = b; k < e; ++k) sum += in[k].avg, p.worst = std::max(p.worst, in[k].worst);
        p.avg = e > b ? sum / static_cast<float>(e - b) : 0.f;
        out.push_back(p);
    }
    return out;
}

// Y ekseni üst sınırı (ms): ortalamanın en yükseğinin 1,3 katı ile en kötü değerlerin %98'lik dilimi arasından büyüğü,
// en az 20, en çok 200 ms, 5 ms'ye yuvarlanır. Tek bir uzun takılma grafiği ezmesin.
inline float chart_ymax(const std::vector<FramePoint>& pts) {
    float avgMax = 0;
    std::vector<float> w;
    w.reserve(pts.size());
    for (const FramePoint& p : pts) avgMax = std::max(avgMax, p.avg), w.push_back(p.worst);
    float p98 = 0;
    if (!w.empty()) {
        const std::size_t k = std::min(w.size() - 1, w.size() * 98 / 100);
        std::nth_element(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(k), w.end());
        p98 = w[k];
    }
    float y = std::max({20.f, avgMax * 1.3f, p98});
    y = std::min(200.f, y);
    return static_cast<float>(static_cast<int>((y + 4.999f) / 5.f)) * 5.f;
}

void frametime_chart(const char* id, const std::vector<FramePoint>& pts, ImVec2 size);

} // namespace hl::ui
