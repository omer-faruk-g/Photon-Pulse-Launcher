// gfx_profile_test.cpp — v6.3 donanım profili önerisi: GPU sınıflandırma ve kademe tablosu.
#include <cstdio>
#include <string>

#include "gfx_profile.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static GfxProfileIn in(const char* dev, unsigned cores, long long ramGb, bool ok = true) {
    GfxProfileIn i;
    i.probeOk = ok;
    i.device = dev;
    i.cores = cores;
    i.ramMb = ramGb * 1024;
    return i;
}

static std::string val(const GfxProfile& p, const char* k) {
    for (const auto& kv : p.render)
        if (kv.first == k) return kv.second;
    for (const auto& kv : p.engine)
        if (kv.first == k) return kv.second;
    return "";
}

int main() {
    check(gfx_is_integrated("Intel(R) UHD Graphics 620"), "Intel UHD tumlesik");
    check(!gfx_is_integrated("Intel(R) Arc(TM) A770 Graphics"), "Intel Arc ayrik");
    check(gfx_is_integrated("AMD Radeon(TM) Graphics"), "AMD APU tumlesik");
    check(gfx_is_integrated("AMD Radeon 780M"), "780M tumlesik");
    check(!gfx_is_integrated("AMD Radeon RX 7800 XT"), "RX 7800 XT ayrik");
    check(!gfx_is_integrated("NVIDIA GeForce RTX 3060"), "RTX 3060 ayrik");
    check(gfx_is_integrated("Adreno (TM) 740"), "Adreno mobil");
    check(gfx_is_software("llvmpipe (LLVM 15.0.7, 256 bits)"), "llvmpipe yazilim");
    check(!gfx_is_software("NVIDIA GeForce RTX 3060"), "RTX yazilim degil");

    check(gfx_profile_pick(in("llvmpipe (LLVM 15)", 16, 32)).tier == GfxTier::Low, "yazilim -> Dusuk");
    check(gfx_profile_pick(in("Intel(R) UHD Graphics 620", 4, 8)).tier == GfxTier::Low, "UHD 4c/8GB -> Dusuk");
    check(gfx_profile_pick(in("AMD Radeon 780M", 16, 32)).tier == GfxTier::Balanced, "780M 16c/32GB -> Dengeli");
    check(gfx_profile_pick(in("NVIDIA GeForce RTX 4070", 16, 32)).tier == GfxTier::Ultra, "RTX 16c/32GB -> Ultra");
    check(gfx_profile_pick(in("NVIDIA GeForce RTX 3060", 8, 16)).tier == GfxTier::High, "RTX 8c/16GB -> Yuksek");
    check(gfx_profile_pick(in("NVIDIA GeForce GTX 1050", 4, 8)).tier == GfxTier::Balanced, "GTX 4c/8GB -> Dengeli");
    check(gfx_profile_pick(in("NVIDIA GeForce RTX 4090", 16, 6)).tier == GfxTier::Low, "6GB RAM -> Dusuk");
    check(gfx_profile_pick(in("", 8, 16, false)).tier == GfxTier::Balanced, "bilinmeyen -> Dengeli");

    const GfxProfile low = gfx_profile_pick(in("Intel(R) UHD Graphics 620", 4, 8));
    check(val(low, "render.scale") == "75" && val(low, "render.cas") == "true", "Dusuk: olcek 75 + CAS");
    const GfxProfile ultra = gfx_profile_pick(in("NVIDIA GeForce RTX 4070", 16, 32));
    check(val(ultra, "render.scale") == "100" && ultra.viewDistance == 24, "Ultra: olcek 100, gorus 24");
    for (int t = 0; t < 4; ++t) {
        bool inRange = true;
        GfxProfile p;
        p = gfx_profile_pick(in(t == 0 ? "llvmpipe" : t == 1 ? "" : t == 2 ? "RTX 3060" : "RTX 4090", t == 2 ? 8 : 16,
                                t == 2 ? 16 : 32, t != 1));
        const int s = std::stoi(val(p, "render.scale"));
        inRange = s >= 50 && s <= 100 && val(p, "framegen.enabled") == "false" && !p.reason.empty();
        check(inRange, "olcek mod araliginda, kare uretimi kapali, gerekce dolu");
        check(p.reason.find(';') == std::string::npos, "gerekcede ';' yok (T() tablosu)");
    }
    std::printf(g_fail ? "SONUC: %d HATA\n" : "SONUC: BASARILI\n", g_fail);
    return g_fail ? 1 : 0;
}
