// skin.cpp — skin editörü + 3B önizleme. Önizleme: kutu yüzleri CPU'da döndürülüp perspektifle izdüşürülür,
// arka yüzler atılır, uzaktan yakına sıralanıp ImDrawList::AddImageQuad ile skin dokusundan çizilir
// (ek shader/GL yükleyici gerekmez; doku en yakın komşu filtreli).
#include "skin.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "i18n.h"
#include "imgui.h"
#include "imgui_impl_opengl3_loader.h"
#include "platform.h"
#include "skinlib.h"

#define STBI_ONLY_PNG
#define STBI_WINDOWS_UTF8
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STBIW_WINDOWS_UTF8
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef GL_NEAREST
#define GL_NEAREST 0x2600
#endif

namespace hl {
namespace {

// Kutu: doku başlangıcı (u,v), boyut (w,h,d), model konumu (alt-sol-arka köşe), katman.
struct Box {
    const char* name;
    int u, v, w, h, d;
    float x, y, z;
    bool overlay;
};

// Model uzayı: +Y yukarı, ön yüz +Z (izleyiciye), karakterin sağı -X. Ayaklar y=0, kafa üstü y=32.
int boxes(bool slim, Box out[12]) {
    const int aw = slim ? 3 : 4;
    const Box b[12] = {
        {"Kafa", 0, 0, 8, 8, 8, -4, 24, -4, false},          {"Şapka", 32, 0, 8, 8, 8, -4, 24, -4, true},
        {"Gövde", 16, 16, 8, 12, 4, -4, 12, -2, false},      {"Ceket", 16, 32, 8, 12, 4, -4, 12, -2, true},
        {"Sağ kol", 40, 16, aw, 12, 4, -4.f - aw, 12, -2, false}, {"Sağ kol 2", 40, 32, aw, 12, 4, -4.f - aw, 12, -2, true},
        {"Sol kol", 32, 48, aw, 12, 4, 4, 12, -2, false},    {"Sol kol 2", 48, 48, aw, 12, 4, 4, 12, -2, true},
        {"Sağ bacak", 0, 16, 4, 12, 4, -4, 0, -2, false},    {"Sağ bacak 2", 0, 32, 4, 12, 4, -4, 0, -2, true},
        {"Sol bacak", 16, 48, 4, 12, 4, 0, 0, -2, false},    {"Sol bacak 2", 0, 48, 4, 12, 4, 0, 0, -2, true},
    };
    std::memcpy(out, b, sizeof(b));
    return 12;
}

struct Face {
    ImVec2 p[4];
    ImVec2 uv[4];
    float  depth;
    float  shade;
    unsigned tex;
};

void set(std::uint8_t* px, int x, int y, std::uint32_t rgba) {
    std::uint8_t* p = px + (y * SkinEditor::W + x) * 4;
    p[0] = rgba >> 24, p[1] = (rgba >> 16) & 255, p[2] = (rgba >> 8) & 255, p[3] = rgba & 255;
}

void fill_rect(std::uint8_t* px, int x, int y, int w, int h, std::uint32_t rgba) {
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) set(px, i, j, rgba);
}

// 64x32 eski biçim: sol kol/bacak, sağdakilerin aynası olarak 64x64 yerleşimine kopyalanır.
void mirror_box(std::uint8_t* px, int su, int sv, int du, int dv, int w, int h, int d) {
    auto copy_flip = [&](int sx, int sy, int dx, int dy, int rw, int rh) {
        for (int j = 0; j < rh; ++j)
            for (int i = 0; i < rw; ++i)
                std::memcpy(px + ((dy + j) * 64 + dx + i) * 4, px + ((sy + j) * 64 + sx + rw - 1 - i) * 4, 4);
    };
    copy_flip(su + d, sv, du + d, dv, w, d);                   // üst
    copy_flip(su + d + w, sv, du + d + w, dv, w, d);           // alt
    copy_flip(su + d + w, sv + d, du, dv + d, d, h);           // sol -> sağ
    copy_flip(su + d, sv + d, du + d, dv + d, w, h);           // ön
    copy_flip(su, sv + d, du + d + w, dv + d, d, h);           // sağ -> sol
    copy_flip(su + 2 * d + w, sv + d, du + 2 * d + w, dv + d, w, h);  // arka
}

std::uint32_t to_rgba(const float c[4]) {
    auto b = [](float f) { return static_cast<std::uint32_t>(std::clamp(f, 0.f, 1.f) * 255.f + 0.5f); };
    return (b(c[0]) << 24) | (b(c[1]) << 16) | (b(c[2]) << 8) | b(c[3]);
}

const float kPalette[16][4] = {
    {0, 0, 0, 1},          {1, 1, 1, 1},          {0.5f, 0.5f, 0.5f, 1}, {0.78f, 0.6f, 0.47f, 1},
    {0.55f, 0.38f, 0.26f, 1}, {0.33f, 0.2f, 0.12f, 1}, {0.9f, 0.2f, 0.2f, 1}, {0.95f, 0.55f, 0.15f, 1},
    {0.98f, 0.85f, 0.2f, 1}, {0.3f, 0.75f, 0.25f, 1}, {0.1f, 0.45f, 0.2f, 1}, {0.2f, 0.75f, 0.8f, 1},
    {0.2f, 0.35f, 0.85f, 1}, {0.15f, 0.15f, 0.45f, 1}, {0.6f, 0.3f, 0.75f, 1}, {0.95f, 0.5f, 0.7f, 1}};

} // namespace

SkinEditor::SkinEditor() { reset_default(); }

void SkinEditor::reset_default() {
    std::memset(px, 0, sizeof(px));
    Box b[12];
    boxes(slim, b);
    const std::uint32_t skin = 0xC69680FF, shirt = 0x33A5B5FF, pants = 0x3A3A8CFF, hair = 0x3B2A1AFF, shoe = 0x555555FF;
    for (const Box& x : b) {
        if (x.overlay) continue;
        std::uint32_t c = skin;
        if (x.v == 16 && x.u == 16) c = shirt;
        if (x.u == 0 && x.v == 16) c = pants;
        if (x.u == 16 && x.v == 48) c = pants;
        fill_rect(px, x.u, x.v, 2 * (x.w + x.d), x.h + x.d, 0);
        fill_rect(px, x.u + x.d, x.v, 2 * x.w, x.d, c);
        fill_rect(px, x.u, x.v + x.d, 2 * (x.w + x.d), x.h, c);
    }
    fill_rect(px, 8, 0, 8, 8, hair);                 // kafa üstü
    fill_rect(px, 0, 8, 32, 2, hair);                // saç çizgisi
    set(px, 10, 12, 0xFFFFFFFF), set(px, 11, 12, 0x3050A0FF);  // gözler
    set(px, 12, 12, 0x3050A0FF), set(px, 13, 12, 0xFFFFFFFF);
    fill_rect(px, 4, 28, 4, 4, shoe), fill_rect(px, 20, 60, 4, 4, shoe);
    dirty = true;
    changed = true;
}

bool SkinEditor::load_png(const std::string& path, std::string& err) {
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!d) {
        err = std::string("PNG okunamadi: ") + stbi_failure_reason();
        return false;
    }
    if (w != 64 || (h != 64 && h != 32)) {
        stbi_image_free(d);
        err = "Skin 64x64 ya da 64x32 olmali (" + std::to_string(w) + "x" + std::to_string(h) + ")";
        return false;
    }
    push_undo();
    std::memset(px, 0, sizeof(px));
    std::memcpy(px, d, static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(d);
    if (h == 32) {
        mirror_box(px, 0, 16, 16, 48, 4, 12, 4);   // sağ bacak -> sol bacak
        mirror_box(px, 40, 16, 32, 48, 4, 12, 4);  // sağ kol -> sol kol
    }
    dirty = true;
    changed = true;
    return true;
}

bool SkinEditor::load_png_mem(const std::string& bytes, std::string& err) {
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()),
                                             &w, &h, &n, 4);
    if (!d) return err = std::string("PNG okunamadi: ") + stbi_failure_reason(), false;
    if (w != 64 || (h != 64 && h != 32)) {
        stbi_image_free(d);
        err = "Skin 64x64 ya da 64x32 olmali (" + std::to_string(w) + "x" + std::to_string(h) + ")";
        return false;
    }
    push_undo();
    std::memset(px, 0, sizeof(px));
    std::memcpy(px, d, static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(d);
    if (h == 32) {
        mirror_box(px, 0, 16, 16, 48, 4, 12, 4);
        mirror_box(px, 40, 16, 32, 48, 4, 12, 4);
    }
    dirty = true;
    changed = true;
    return true;
}

static void append_png(void* ctx, void* data, int size) { static_cast<std::string*>(ctx)->append(static_cast<char*>(data), size); }

std::string SkinEditor::png_bytes() const {
    std::string out;
    stbi_write_png_to_func(append_png, &out, W, H, 4, px, W * 4);
    return out;
}

void SkinEditor::set_cape(const std::uint8_t* rgba) {
    std::memcpy(cape, rgba, sizeof(cape));
    hasCape = true;
    capeDirty = true;
}

void SkinEditor::clear_cape() { hasCape = false; }

bool SkinEditor::save_cape_png(const std::string& path, std::string& err) const {
    std::error_code ec;
    const fs::path p = P(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    if (!stbi_write_png(path.c_str(), kCapeW, kCapeH, 4, cape, kCapeW * 4)) return err = "PNG yazilamadi: " + path, false;
    return true;
}

bool SkinEditor::save_png(const std::string& path, std::string& err) const {
    std::error_code ec;
    const fs::path p = P(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    if (!stbi_write_png(path.c_str(), W, H, 4, px, W * 4)) {
        err = "PNG yazilamadi: " + path;
        return false;
    }
    return true;
}

void SkinEditor::push_undo() {
    std::memcpy(undo[undoHead], px, sizeof(px));
    undoHead = (undoHead + 1) % kUndo;
    if (undoCount < kUndo) ++undoCount;
}

void SkinEditor::pop_undo() {
    if (undoCount == 0) return;
    undoHead = (undoHead + kUndo - 1) % kUndo;
    --undoCount;
    std::memcpy(px, undo[undoHead], sizeof(px));
    dirty = true;
    changed = true;
}

static void upload_tex(unsigned int& tex, int w, int h, const std::uint8_t* px) {
    if (!tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
}

void SkinEditor::upload() {
    if (capeDirty && hasCape) upload_tex(capeTex, kCapeW, kCapeH, cape), capeDirty = false;
    if (!dirty) return;
    upload_tex(tex, W, H, px);
    dirty = false;
}

// ---- 3B önizleme ----
namespace {
struct Xform {  // model uzayında katı dönüşüm: önce Y ekseni etrafında 180° (pelerin), sonra üst kenardan eğim
    bool  flip = false;
    float tilt = 0.f, py = 0.f, pz = 0.f;  // eğim açısı ve dönme ekseni (y, z)
    void apply(float& x, float& y, float& z) const {
        if (flip) x = -x, z = -z;
        if (tilt != 0.f) {
            const float dy = y - py, dz = z - pz, c = std::cos(tilt), s = std::sin(tilt);
            y = py + dy * c - dz * s;
            z = pz + dz * c + dy * s;
        }
    }
};
} // namespace

static void draw_preview_impl(SkinEditor& e, ImVec2 size, bool interactive) {
    ImGui::InvisibleButton("##onizleme", size);
    if (interactive && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0)) {
        e.yaw += ImGui::GetIO().MouseDelta.x * 0.01f;
        e.pitch = std::clamp(e.pitch + ImGui::GetIO().MouseDelta.y * 0.01f, -1.2f, 1.2f);
    }
    const ImVec2 o = ImGui::GetItemRectMin();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + size.x, o.y + size.y), IM_COL32(32, 36, 44, 255), 6.f);

    const float cy = std::cos(e.yaw), sy = std::sin(e.yaw), cp = std::cos(e.pitch), sp = std::sin(e.pitch);
    const float scale = size.y / 44.f, camDist = 60.f;
    std::vector<Face> faces;
    faces.reserve(80);
    auto project = [&](float x, float y, float z, float& depth) {
        y -= 16.f;  // modelin ortası
        const float x1 = x * cy + z * sy, z1 = -x * sy + z * cy;  // Y ekseni etrafında
        const float y2 = y * cp - z1 * sp, z2 = y * sp + z1 * cp; // X ekseni etrafında
        const float persp = camDist / (camDist - z2);
        depth = z2;
        return ImVec2(o.x + size.x * 0.5f + x1 * scale * persp, o.y + size.y * 0.5f - y2 * scale * persp);
    };
    // Bir kutunun görünen yüzleri (doku boyutu tw x th, dokudaki kutu yerleşimi Minecraft düzeninde).
    auto emit = [&](const Box& x, float inf, float tw, float th, const Xform& xf, unsigned tex) {
        const float x0 = x.x - inf, y0 = x.y - inf, z0 = x.z - inf;
        const float x1 = x.x + x.w + inf, y1 = x.y + x.h + inf, z1 = x.z + x.d + inf;
        // Her yüz: dışarıdan bakınca TL, TR, BR, BL köşeleri + doku dikdörtgeni + gölge.
        struct F { float c[4][3]; int tu, tv, tw, th; float shade; } fs[6] = {
            {{{x0, y1, z1}, {x1, y1, z1}, {x1, y0, z1}, {x0, y0, z1}}, x.u + x.d, x.v + x.d, x.w, x.h, 1.f},            // ön
            {{{x1, y1, z0}, {x0, y1, z0}, {x0, y0, z0}, {x1, y0, z0}}, x.u + 2 * x.d + x.w, x.v + x.d, x.w, x.h, 0.75f}, // arka
            {{{x0, y1, z0}, {x0, y1, z1}, {x0, y0, z1}, {x0, y0, z0}}, x.u, x.v + x.d, x.d, x.h, 0.85f},                // sağ (-X)
            {{{x1, y1, z1}, {x1, y1, z0}, {x1, y0, z0}, {x1, y0, z1}}, x.u + x.d + x.w, x.v + x.d, x.d, x.h, 0.85f},    // sol (+X)
            {{{x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1}}, x.u + x.d, x.v, x.w, x.d, 1.f},                  // üst
            {{{x0, y0, z1}, {x1, y0, z1}, {x1, y0, z0}, {x0, y0, z0}}, x.u + x.d + x.w, x.v, x.w, x.d, 0.6f},          // alt
        };
        // Ressam sıralaması kutu merkezine göre: yüz merkezine göre sıralamak, bitişik kutularda iç yüzü öne alıyordu.
        // Görünür yüzleri aynı dışbükey kutuya ait olanlar çakışmaz; katman kutusu, aynı merkezli taban kutusundan sonra.
        float bx = (x0 + x1) * 0.5f, by = (y0 + y1) * 0.5f, bz = (z0 + z1) * 0.5f, boxDepth;
        xf.apply(bx, by, bz);
        project(bx, by, bz, boxDepth);
        for (const F& f : fs) {
            Face out;
            for (int k = 0; k < 4; ++k) {
                float px = f.c[k][0], py = f.c[k][1], pz = f.c[k][2], d;
                xf.apply(px, py, pz);
                out.p[k] = project(px, py, pz, d);
            }
            const ImVec2 a(out.p[1].x - out.p[0].x, out.p[1].y - out.p[0].y), c(out.p[2].x - out.p[0].x, out.p[2].y - out.p[0].y);
            if (a.x * c.y - a.y * c.x <= 0) continue;  // arka yüz
            const float in = 0.01f;  // komşu teksele taşmasın
            const float u0 = (f.tu + in) / tw, v0 = (f.tv + in) / th, u1 = (f.tu + f.tw - in) / tw, v1 = (f.tv + f.th - in) / th;
            out.uv[0] = ImVec2(u0, v0), out.uv[1] = ImVec2(u1, v0), out.uv[2] = ImVec2(u1, v1), out.uv[3] = ImVec2(u0, v1);
            out.depth = boxDepth + (x.overlay ? 0.001f : 0.f);
            out.shade = f.shade;
            out.tex = tex;
            faces.push_back(out);
        }
    };
    Box b[12];
    boxes(e.slim, b);
    for (int i = 0; i < 12; ++i) {
        if (b[i].overlay && !e.overlay) continue;
        emit(b[i], b[i].overlay ? (i < 2 ? 0.5f : 0.25f) : 0.f, 64.f, 64.f, Xform{}, e.tex);
    }
    if (e.hasCape && e.showCape && e.capeTex) {
        // Pelerin kutusu (doku 64x32, u=0 v=0, 10x16x1): yerel uzayda gövdenin önünde kurulur, Y etrafında 180°
        // çevrilerek sırta gelir (dış yüz dokunun (1,1) bölgesi arkaya bakar), sonra omuzdan hafifçe geriye eğilir.
        const Box cape{"Pelerin", 0, 0, 10, 16, 1, -5, 8, 2, false};
        Xform xf;
        xf.flip = true, xf.tilt = 0.12f, xf.py = 24.f, xf.pz = -2.f;
        emit(cape, 0.f, 64.f, 32.f, xf, e.capeTex);
    }
    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.depth < b.depth; });
    dl->PushClipRect(o, ImVec2(o.x + size.x, o.y + size.y), true);
    for (const Face& f : faces) {
        const int s = static_cast<int>(f.shade * 255);
        dl->AddImageQuad(static_cast<ImTextureID>(f.tex), f.p[0], f.p[1], f.p[2], f.p[3], f.uv[0], f.uv[1], f.uv[2],
                         f.uv[3], IM_COL32(s, s, s, 255));
    }
    dl->PopClipRect();
    if (interactive) dl->AddText(ImVec2(o.x + 8, o.y + 6), IM_COL32(180, 180, 190, 255), T("Sürükle: döndür"));
}

void SkinEditor::draw_preview(ImVec2 size) {
    upload();
    draw_preview_impl(*this, size, true);
}

// 2B önizleme: skin (64x64) ve pelerin (64x32) dokuları düz, dama desenli zeminde.
void SkinEditor::draw_flat(ImVec2 size) {
    upload();
    ImGui::InvisibleButton("##duz", size);
    const ImVec2 o = ImGui::GetItemRectMin();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + size.x, o.y + size.y), IM_COL32(32, 36, 44, 255), 6.f);
    const float pad = 12.f, capeH = hasCape ? 0.5f : 0.f;
    const float side = std::min(size.x - 2 * pad, (size.y - 3 * pad) / (1.f + capeH));
    auto checker = [&](ImVec2 a, float w, float h, int cols, int rows) {
        const float cw = w / cols, ch = h / rows;
        for (int j = 0; j < rows; ++j)
            for (int i = 0; i < cols; ++i)
                dl->AddRectFilled(ImVec2(a.x + i * cw, a.y + j * ch), ImVec2(a.x + (i + 1) * cw, a.y + (j + 1) * ch),
                                  ((i + j) & 1) ? IM_COL32(70, 70, 76, 255) : IM_COL32(52, 52, 58, 255));
    };
    const ImVec2 s0(o.x + (size.x - side) * 0.5f, o.y + pad);
    checker(s0, side, side, 16, 16);
    dl->AddImage(static_cast<ImTextureID>(tex), s0, ImVec2(s0.x + side, s0.y + side));
    if (hasCape && capeTex) {
        const ImVec2 c0(s0.x, s0.y + side + pad);
        checker(c0, side, side * 0.5f, 16, 8);
        dl->AddImage(static_cast<ImTextureID>(capeTex), c0, ImVec2(c0.x + side, c0.y + side * 0.5f));
    }
}

// ---- Tuval ----
static void flood(SkinEditor& e, int x, int y, std::uint32_t to) {
    auto at = [&](int i, int j) {
        const std::uint8_t* p = e.px + (j * 64 + i) * 4;
        return (std::uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
    };
    const std::uint32_t from = at(x, y);
    if (from == to) return;
    std::vector<int> st{y * 64 + x};
    while (!st.empty()) {
        const int k = st.back();
        st.pop_back();
        const int i = k & 63, j = k >> 6;
        if (at(i, j) != from) continue;
        set(e.px, i, j, to);
        if (i > 0) st.push_back(k - 1);
        if (i < 63) st.push_back(k + 1);
        if (j > 0) st.push_back(k - 64);
        if (j < 63) st.push_back(k + 64);
    }
}

static void draw_canvas(SkinEditor& e) {
    const float z = static_cast<float>(e.zoom);
    const ImVec2 size(64 * z, 64 * z);
    ImGui::InvisibleButton("##tuval", size);
    const ImVec2 o = ImGui::GetItemRectMin();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int j = 0; j < 16; ++j)  // şeffaflık için dama deseni
        for (int i = 0; i < 16; ++i)
            dl->AddRectFilled(ImVec2(o.x + i * 4 * z, o.y + j * 4 * z), ImVec2(o.x + (i + 1) * 4 * z, o.y + (j + 1) * 4 * z),
                              ((i + j) & 1) ? IM_COL32(70, 70, 76, 255) : IM_COL32(52, 52, 58, 255));
    dl->AddImage(static_cast<ImTextureID>(e.tex), o, ImVec2(o.x + size.x, o.y + size.y));
    if (e.grid && z >= 6)
        for (int i = 0; i <= 64; ++i) {
            const ImU32 c = (i % 8 == 0) ? IM_COL32(255, 255, 255, 40) : IM_COL32(255, 255, 255, 14);
            dl->AddLine(ImVec2(o.x + i * z, o.y), ImVec2(o.x + i * z, o.y + size.y), c);
            dl->AddLine(ImVec2(o.x, o.y + i * z), ImVec2(o.x + size.x, o.y + i * z), c);
        }
    if (e.guides) {
        Box b[12];
        boxes(e.slim, b);
        for (const Box& x : b) {
            const ImU32 c = x.overlay ? IM_COL32(255, 200, 60, 150) : IM_COL32(90, 200, 255, 150);
            const ImVec2 a(o.x + x.u * z, o.y + x.v * z);
            dl->AddRect(a, ImVec2(a.x + 2 * (x.w + x.d) * z, a.y + (x.h + x.d) * z), c);
            dl->AddText(ImVec2(a.x + 2, a.y + 1), c, x.name);
        }
    }

    if (!ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
        e.stroking = false;
        return;
    }
    const ImVec2 m = ImGui::GetIO().MousePos;
    const int px = static_cast<int>((m.x - o.x) / z), py = static_cast<int>((m.y - o.y) / z);
    if (px < 0 || py < 0 || px >= 64 || py >= 64) return;
    const std::uint8_t* cur = e.px + (py * 64 + px) * 4;
    ImGui::SetTooltip("%d, %d  #%02X%02X%02X%02X", px, py, cur[0], cur[1], cur[2], cur[3]);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {  // sağ tık: her araçta damlalık
        for (int k = 0; k < 4; ++k) e.color[k] = cur[k] / 255.f;
        return;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !ImGui::IsItemActive()) {
        e.stroking = false;
        return;
    }
    if (e.tool == SkinEditor::Picker) {
        for (int k = 0; k < 4; ++k) e.color[k] = cur[k] / 255.f;
        return;
    }
    if (!e.stroking) {  // vuruş başında bir geri alma adımı
        e.push_undo();
        e.stroking = true;
        if (e.tool == SkinEditor::Fill) {
            flood(e, px, py, to_rgba(e.color));
            e.dirty = e.changed = true;
        }
    }
    if (e.tool == SkinEditor::Fill) return;
    const std::uint32_t c = e.tool == SkinEditor::Eraser ? 0u : to_rgba(e.color);
    const int r0 = -(e.brush - 1) / 2, r1 = e.brush / 2;
    for (int j = r0; j <= r1; ++j)
        for (int i = r0; i <= r1; ++i)
            if (px + i >= 0 && px + i < 64 && py + j >= 0 && py + j < 64) set(e.px, px + i, py + j, c);
    e.dirty = e.changed = true;
}

void SkinEditor::draw_ui(const std::string& gameDir, bool& requestSave) {
    upload();
    // Sol: araçlar
    ImGui::BeginChild("##araclar", ImVec2(272, 0), ImGuiChildFlags_Borders);
    ImGui::SeparatorText(T("Araç"));
    int t = tool;
    ImGui::RadioButton(T("Fırça (B)"), &t, Brush);
    ImGui::RadioButton(T("Silgi (E)"), &t, Eraser);
    ImGui::RadioButton(T("Damlalık (I)"), &t, Picker);
    ImGui::RadioButton(T("Doldur (F)"), &t, Fill);
    tool = static_cast<Tool>(t);
    ImGui::SliderInt(T("Boyut"), &brush, 1, 3);
    ImGui::SliderInt(T("Yakınlık"), &zoom, 4, 12);
    ImGui::SeparatorText(T("Renk"));
    ImGui::ColorEdit4("##renk", color, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf);
    for (int i = 0; i < 16; ++i) {
        ImGui::PushID(i);
        if (ImGui::ColorButton("##p", ImVec4(kPalette[i][0], kPalette[i][1], kPalette[i][2], kPalette[i][3]),
                               ImGuiColorEditFlags_NoTooltip, ImVec2(22, 22)))
            std::memcpy(color, kPalette[i], sizeof(color));
        ImGui::PopID();
        if (i % 8 != 7) ImGui::SameLine();
    }
    ImGui::SeparatorText(T("Görünüm"));
    ImGui::Checkbox(T("Izgara"), &grid);
    ImGui::Checkbox(T("Bölge kılavuzu"), &guides);
    ImGui::Checkbox(T("2. katman"), &overlay);
    bool s = slim;
    if (ImGui::Checkbox(T("İnce kol (slim)"), &s)) slim = s, changed = true;
    ImGui::SeparatorText(T("Dosya"));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##yol", T("PNG yolu (ya da sürükle-bırak)"), pathBuf, sizeof(pathBuf));
    if (ImGui::Button(T("İçe aktar"))) {
        std::string err;
        status = load_png(pathBuf, err) ? std::string(T("Yüklendi")) : err;
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Dışa aktar"))) {
        std::string err;
        status = save_png(pathBuf, err) ? std::string("Kaydedildi: ") + pathBuf : err;
    }
    if (ImGui::Button(T("Geri al (Ctrl+Z)")) ) pop_undo();
    ImGui::SameLine();
    if (ImGui::Button(T("Sıfırla"))) push_undo(), reset_default();
    ImGui::Spacing();
    if (ImGui::Button(changed ? T("Oyuna kaydet *##kaydet") : T("Oyuna kaydet##kaydet"), ImVec2(-1, 34))) requestSave = true;
    ImGui::TextDisabled("%s", (gameDir + "/hybridengine/skin.png").c_str());
    if (!status.empty()) ImGui::TextWrapped("%s", status.c_str());
    ImGui::EndChild();

    // Kısayollar (metin kutusu odakta değilken)
    if (!ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_B)) tool = Brush;
        if (ImGui::IsKeyPressed(ImGuiKey_E)) tool = Eraser;
        if (ImGui::IsKeyPressed(ImGuiKey_I)) tool = Picker;
        if (ImGui::IsKeyPressed(ImGuiKey_F)) tool = Fill;
        if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) pop_undo();
    }

    ImGui::SameLine();
    ImGui::BeginChild("##tuvalkutu", ImVec2(64.f * zoom + 16, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    draw_canvas(*this);
    ImGui::EndChild();
    ImGui::SameLine();
    upload();  // tuvalde çizilen değişiklik önizlemeye aynı karede yansısın
    const float h = ImGui::GetContentRegionAvail().y;
    draw_preview_impl(*this, ImVec2(ImGui::GetContentRegionAvail().x, h), true);
}

} // namespace hl
