// cull.h — AABB frustum culling: skaler + AVX2 (x86-64, çalışma anında seçilir) + NEON (ARM64, her zaman).
#pragma once
#include <cstdint>

namespace hybrid {

// 6 frustum düzlemi, 8'e dolgulu (AVX2 broadcast için hizalı). İçeride: n·p + d >= 0.
struct alignas(64) Frustum {
    float nx[8];
    float ny[8];
    float nz[8];
    float d[8];
};
static_assert(sizeof(Frustum) == 128, "Frustum Java tarafiyla ayni 128 bayt olmali");

// Section kutuları SoA: her eksen ayrı, 64 bayt hizalı dizi (ardışık okuma = tam cache line).
enum Axis : int { kMinX = 0, kMinY, kMinZ, kMaxX, kMaxY, kMaxZ, kAxisCount };

// outMask: bit i = 1 → kutu i görünür. (count + 7) / 8 bayt yazılır.
using CullFn = void (*)(const Frustum& f, const float* const soa[kAxisCount],
                        std::uint32_t count, std::uint8_t* outMask);

// [begin, count) aralığını skaler işler; begin 8'in katı olmalı (bayt sınırı).
void cull_scalar_range(const Frustum& f, const float* const soa[kAxisCount],
                       std::uint32_t begin, std::uint32_t count, std::uint8_t* outMask);

void cull_scalar(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
                 std::uint8_t* outMask);
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
void cull_avx2(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
               std::uint8_t* outMask);
#endif
#if defined(__aarch64__)
void cull_neon(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
               std::uint8_t* outMask);
#endif

// DLL yüklenirken bir kez seçilen en hızlı yol: x86-64'te CPU + işletim sistemi AVX2/FMA destekliyorsa AVX2,
// ARM64'te NEON, diğerlerinde skaler.
CullFn cull_best();
bool   cull_uses_avx2();
constexpr int kCullScalar = 0, kCullAvx2 = 1, kCullNeon = 2;
int         cull_path();       // kCull* (JNI cpuPath)
const char* cull_path_name();  // skaler / AVX2+FMA / NEON

} // namespace hybrid
