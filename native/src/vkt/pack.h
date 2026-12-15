// pack.h — v7.1 hibrit Vulkan arazi hattı: yüz paketleri (Java FacePacker ile bit bit aynı yerleşim).
//
// Tam küp yüzü = 1 instance. Vertex shader 4 köşeyi gl_VertexIndex'ten kurar, yüz bilgisini SSBO'dan çeker.
//
// Kompakt paket (8 bayt, uint64 küçük uç) — ışığı 4 köşede aynı olan yüzler:
//   0-3 x | 4-7 y | 8-11 z | 12-14 yön | 15-29 sprite (15 bit) | 30-32 UV yönü | 33-35 malzeme
//   36-43 renk paleti indisi | 44-47 blok ışığı seviyesi | 48-51 gökyüzü ışığı seviyesi | 52-63 AO 4 x 3 bit
// Geniş paket (16 bayt) — köşe başına ışık farklıysa:
//   kelime0: 0-43 kompakt ile aynı | 44-55 AO 4 x 3 bit | 56-63 0
//   kelime1: köşe k için 16k: blok ışığı (8 bit), 16k+8: gökyüzü ışığı (8 bit) (Sodium'un ham 0-255 değerleri)
//
// Yön: Minecraft Direction sırası (0 aşağı -Y, 1 yukarı +Y, 2 kuzey -Z, 3 güney +Z, 4 batı -X, 5 doğu +X).
// Köşe k: (s,t) = (0,0) (1,0) (1,1) (0,1); konum = taban + s*U + t*V, U x V dışa bakar (dışarıdan saat yönü tersi).
// UV yönü o: (s,t) -> çevir (o & 4: s = 1 - s) -> o & 3 kez 90° döndür ((s,t) -> (t, 1 - s)) = sprite içi (a,b).
// AO: köşe değeri = AO_LEVELS[i] * yön gölgesi (boyuta göre, uniform). Malzeme = Sodium MaterialParameters bitleri.
#pragma once
#include <cstdint>

namespace hybrid::vkt {

constexpr int kDirCount = 6;
constexpr int kStreamCompact = 0, kStreamWide = 1, kStreamCount = 2;
constexpr std::uint32_t kMaxSprites = 1U << 15;
constexpr std::uint32_t kMaxPalette = 256;
constexpr float kAoLevels[8] = {1.0F, 0.8F, 0.6F, 0.4F, 0.2F, 0.0F, 0.0F, 0.0F};  // 5-7 kullanılmaz

// Yön başına taban ofseti ve U, V eksenleri (blok köşesinden).
struct DirAxes {
    std::int8_t base[3];
    std::int8_t u[3];
    std::int8_t v[3];
};
constexpr DirAxes kDirAxes[kDirCount] = {
    {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}},  // -Y
    {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},  // +Y
    {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}},  // -Z
    {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  // +Z
    {{0, 0, 0}, {0, 0, 1}, {0, 1, 0}},  // -X
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  // +X
};
constexpr std::uint8_t kCornerS[4] = {0, 1, 1, 0};
constexpr std::uint8_t kCornerT[4] = {0, 0, 1, 1};

// UV yönü o için köşe k'nın sprite içi (a,b) koordinatı (0 ya da 1).
constexpr void orient_uv(int o, int k, int& a, int& b) {
    int s = kCornerS[k], t = kCornerT[k];
    if (o & 4) s = 1 - s;
    for (int r = 0; r < (o & 3); ++r) {
        const int ns = t, nt = 1 - s;
        s = ns, t = nt;
    }
    a = s, b = t;
}

struct Face {  // çözülmüş yüz (test ve referans çizici için)
    int x, y, z, dir, sprite, orient, material, tint;
    int ao[4];          // AO seviye indisi
    int block[4];       // 0-255 ham ışık (kompaktta seviye * 16)
    int sky[4];
};

constexpr std::uint64_t bits(std::uint64_t v, int at, int n) { return (v & ((1ULL << n) - 1ULL)) << at; }
constexpr int field(std::uint64_t w, int at, int n) { return static_cast<int>((w >> at) & ((1ULL << n) - 1ULL)); }

inline std::uint64_t head_bits(const Face& f) {
    return bits(f.x, 0, 4) | bits(f.y, 4, 4) | bits(f.z, 8, 4) | bits(f.dir, 12, 3) | bits(f.sprite, 15, 15) |
           bits(f.orient, 30, 3) | bits(f.material, 33, 3) | bits(f.tint, 36, 8);
}

inline std::uint64_t encode_compact(const Face& f) {
    std::uint64_t w = head_bits(f) | bits(f.block[0] >> 4, 44, 4) | bits(f.sky[0] >> 4, 48, 4);
    for (int k = 0; k < 4; ++k) w |= bits(f.ao[k], 52 + 3 * k, 3);
    return w;
}

inline void encode_wide(const Face& f, std::uint64_t out[2]) {
    std::uint64_t w = head_bits(f);
    for (int k = 0; k < 4; ++k) w |= bits(f.ao[k], 44 + 3 * k, 3);
    std::uint64_t l = 0;
    for (int k = 0; k < 4; ++k) l |= bits(f.block[k], 16 * k, 8) | bits(f.sky[k], 16 * k + 8, 8);
    out[0] = w, out[1] = l;
}

inline void decode_head(std::uint64_t w, Face& f) {
    f.x = field(w, 0, 4), f.y = field(w, 4, 4), f.z = field(w, 8, 4), f.dir = field(w, 12, 3);
    f.sprite = field(w, 15, 15), f.orient = field(w, 30, 3), f.material = field(w, 33, 3), f.tint = field(w, 36, 8);
}

inline Face decode_compact(std::uint64_t w) {
    Face f{};
    decode_head(w, f);
    for (int k = 0; k < 4; ++k) {
        f.block[k] = field(w, 44, 4) << 4;
        f.sky[k] = field(w, 48, 4) << 4;
        f.ao[k] = field(w, 52 + 3 * k, 3);
    }
    return f;
}

inline Face decode_wide(const std::uint64_t in[2]) {
    Face f{};
    decode_head(in[0], f);
    for (int k = 0; k < 4; ++k) {
        f.ao[k] = field(in[0], 44 + 3 * k, 3);
        f.block[k] = field(in[1], 16 * k, 8);
        f.sky[k] = field(in[1], 16 * k + 8, 8);
    }
    return f;
}

inline int dir_of(std::uint64_t word0) { return field(word0, 12, 3); }

// Bir paketin doğrulaması (negatif testler + yükleme): yön 0-5, AO 0-4, palet indisi palet içinde.
inline bool valid_compact(std::uint64_t w, std::uint32_t paletteCount, std::uint32_t spriteCount) {
    if (field(w, 12, 3) >= kDirCount) return false;
    if (static_cast<std::uint32_t>(field(w, 15, 15)) >= spriteCount) return false;
    if (static_cast<std::uint32_t>(field(w, 36, 8)) >= paletteCount) return false;
    for (int k = 0; k < 4; ++k)
        if (field(w, 52 + 3 * k, 3) > 4) return false;
    return true;
}
inline bool valid_wide(const std::uint64_t in[2], std::uint32_t paletteCount, std::uint32_t spriteCount) {
    const std::uint64_t w = in[0];
    if (field(w, 12, 3) >= kDirCount) return false;
    if (static_cast<std::uint32_t>(field(w, 15, 15)) >= spriteCount) return false;
    if (static_cast<std::uint32_t>(field(w, 36, 8)) >= paletteCount) return false;
    for (int k = 0; k < 4; ++k)
        if (field(w, 44 + 3 * k, 3) > 4) return false;
    return (w >> 56) == 0;
}

} // namespace hybrid::vkt
