// ui_backdrop.cpp — v5.1 zemin ve buzlu cam: yumuşak organik vurgu lekeleri CPU'da bir kez çizilir, bir kopyası
// bulanıklaştırılır ve iki küçük dokuya yüklenir. Kartlar kendi altına düşen bulanık parçayı çizer (buzlu cam görünümü).
// Doku yalnızca pencere boyutu, tema ya da vurgu değişince yeniden üretilir: kare başına GPU işi iki doku çizimidir,
// ekran yakalama veya çok geçişli shader yoktur. Oyun açıkken launcher hiç çizmediği için bu kod da hiç çalışmaz.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "imgui_impl_opengl3_loader.h"
#include "ui.h"
#include "ui_fx.h"

namespace hl::ui::fx {

namespace {

struct Tex {
    unsigned id = 0;
    int w = 0, h = 0;
};
Tex  g_sharp, g_blur;
bool g_dirty = true;
int  g_vw = 0, g_vh = 0;

void upload(Tex& t, int w, int h, const std::vector<unsigned>& px) {
    if (!t.id) glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    t.w = w, t.h = h;
}

} // namespace

void backdrop_invalidate() { g_dirty = true; }

namespace {

void ensure(ImVec2 size) {
    const int vw = static_cast<int>(size.x), vh = static_cast<int>(size.y);
    if (!g_dirty && vw == g_vw && vh == g_vh && g_sharp.id) return;
    g_dirty = false, g_vw = vw, g_vh = vh;
    // Zemin yarım, bulanık kopya dörtte bir çözünürlükte (doğrusal süzme ile yumuşak büyür).
    const int sw = std::max(8, vw / 2), sh = std::max(8, vh / 2);
    std::vector<unsigned> px;
    Palette p = palette();
    p.light = kLight, p.bg = kBg, p.accent = kAccent, p.second = kSecond;  // geçiş sırasında ekrandaki karışım
    backdrop_pixels(sw, sh, p, px);
    upload(g_sharp, sw, sh, px);
    const int bw = std::max(4, sw / 2), bh = std::max(4, sh / 2);
    std::vector<unsigned> small(static_cast<std::size_t>(bw) * bh);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) small[static_cast<std::size_t>(y) * bw + x] = px[static_cast<std::size_t>(y * 2) * sw + x * 2];
    blur_pixels(small, bw, bh, std::max(2, bw / 40), 3);
    upload(g_blur, bw, bh, small);
}

} // namespace

void backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    ensure(ImVec2(b.x - a.x, b.y - a.y));
    dl->AddImage(static_cast<ImTextureID>(g_sharp.id), a, b);
}

void frost(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding) {
    if (!g_blur.id || g_vw <= 0 || g_vh <= 0) return;
    const ImVec2 o = ImGui::GetMainViewport()->Pos;
    const ImVec2 uv0((a.x - o.x) / static_cast<float>(g_vw), (a.y - o.y) / static_cast<float>(g_vh));
    const ImVec2 uv1((b.x - o.x) / static_cast<float>(g_vw), (b.y - o.y) / static_cast<float>(g_vh));
    dl->AddImageRounded(static_cast<ImTextureID>(g_blur.id), a, b, uv0, uv1, IM_COL32_WHITE, rounding);
}

} // namespace hl::ui::fx
