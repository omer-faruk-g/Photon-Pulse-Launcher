// common.glsl — v7.1 hibrit Vulkan arazi hattı: ortak bağlamalar ve paket çözme (native/src/vkt/pack.h ile aynı).
// Kare verisi (std140). Konumlar kameraya göre: (bölüm kökeni - kamera tam sayı) - kamera kesir.
layout(std140, set = 0, binding = 0) uniform Frame {
    mat4 mvp;          // MC projection * modelView (GL kırpma uzayı)
    mat4 prevMvp;      // önceki karenin mvp'si, şimdiki kamera-göreli koordinatlara taşınmış (Hi-Z)
    ivec4 camInt;      // xyz: kamera blok konumu
    vec4 camFrac;      // xyz: kesir
    vec4 fogColor;
    vec4 fog;          // x,y: çevresel sis başlangıç/bitiş, z,w: görüş mesafesi sisi başlangıç/bitiş
    vec4 shrink;       // xy: atlas UV içe çekme
    vec4 shade[2];     // yön gölgeleri: shade[0] = -Y +Y -Z +Z, shade[1].xy = -X +X
    vec4 planes[6];    // frustum düzlemleri (kamera-göreli), içeride dot(n,p)+d >= 0
    uvec4 info;        // x: bölüm yuvası sayısı, y: bayraklar (1 Hi-Z), z: Hi-Z mip sayısı, w: en fazla çizim
    vec4 hizSize;      // xy: Hi-Z mip0 boyutu
} F;

layout(std430, set = 0, binding = 1) readonly buffer Sections { uint rec[]; };   // yuva başına 32 uint
layout(std430, set = 0, binding = 2) readonly buffer PoolC { uvec2 qc[]; };
layout(std430, set = 0, binding = 3) readonly buffer PoolW { uvec4 qw[]; };
layout(std430, set = 0, binding = 4) readonly buffer PoolU { uint pu[]; };
layout(std430, set = 0, binding = 5) readonly buffer Sprites { vec4 spr[]; };

// Bölüm kaydı yerleşimi (renderer.cpp kRec*): 0-2 köken (blok), 3 bayrak, 4 palet ofseti (uint),
// 5 + 2*(akış*6 + yön): ilk instance, sayı.
const uint REC_WORDS = 32u;
const uint REC_FLAGS = 3u, REC_PALETTE = 4u, REC_RANGES = 5u;

const vec3 DIR_BASE[6] = vec3[6](vec3(0,0,0), vec3(0,1,0), vec3(0,0,0), vec3(0,0,1), vec3(0,0,0), vec3(1,0,0));
const vec3 DIR_U[6] = vec3[6](vec3(1,0,0), vec3(0,0,1), vec3(0,1,0), vec3(1,0,0), vec3(0,0,1), vec3(0,1,0));
const vec3 DIR_V[6] = vec3[6](vec3(0,0,1), vec3(1,0,0), vec3(1,0,0), vec3(0,1,0), vec3(0,1,0), vec3(0,0,1));
const float AO_LEVELS[8] = float[8](1.0, 0.8, 0.6, 0.4, 0.2, 0.0, 0.0, 0.0);

uint bitsAt(uvec2 w, uint at, uint n) {  // 64 bitlik kelimeden alan (at + n <= 64)
    uint mask = (n == 32u) ? 0xFFFFFFFFu : ((1u << n) - 1u);
    if (at >= 32u) return (w.y >> (at - 32u)) & mask;
    if (at + n <= 32u) return (w.x >> at) & mask;
    return ((w.x >> at) | (w.y << (32u - at))) & mask;
}

float dirShade(uint d) { return d < 4u ? F.shade[0][d] : F.shade[1][d - 4u]; }

vec2 orientUv(uint o, uint k) {
    uint s = (k == 1u || k == 2u) ? 1u : 0u;
    uint t = (k >= 2u) ? 1u : 0u;
    if ((o & 4u) != 0u) s = 1u - s;
    for (uint r = 0u; r < (o & 3u); ++r) { uint ns = t; t = 1u - s; s = ns; }
    return vec2(float(s), float(t));
}
