// gl_backend.cpp — OpenGLBackend: GL çağrısı yapmaz. Java'nın render thread'inde okuduğu GL sürümü, renderer ve
// vendor dizilerinden yetenek tablosu çıkarır; ortak yardımcılar (neden satırları, özellik adları) da burada.
#include "backend.h"
#include "backend_impl.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace hybrid::gfx {

namespace {

// Büyük/küçük harf duyarsız alt dizi araması (ASCII).
bool icontains(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return false;
    const std::size_t n = std::strlen(needle);
    for (const char* p = hay; *p; ++p) {
        std::size_t i = 0;
        while (i < n && p[i] &&
               std::tolower(static_cast<unsigned char>(p[i])) == std::tolower(static_cast<unsigned char>(needle[i])))
            ++i;
        if (i == n) return true;
    }
    return false;
}

} // namespace

bool contains_ci(const char* hay, const char* needle) { return icontains(hay, needle); }

const char* feature_name(std::uint32_t f) {
    switch (f) {
    case kFeatRenderScale: return "render olcegi";
    case kFeatCas: return "CAS keskinlestirme";
    case kFeatFrameGen: return "kare uretimi";
    case kFeatHiZ: return "Hi-Z culling";
    case kFeatPlayerCull: return "oyuncu culling";
    case kFeatZoom: return "zoom";
    default: return "ozellik";
    }
}

void append_reason(char* why, std::size_t cap, const char* feature, const char* reason) {
    if (!why || cap == 0) return;
    const std::size_t used = std::strlen(why);
    if (used + 1 >= cap) return;
    std::snprintf(why + used, cap - used, "%s%s: %s", used ? "\n" : "", feature, reason);
}

std::uint32_t gl_caps(const GlInfo& gl) {
    std::uint32_t c = gl.extra;
    if (gl.major >= 3) c |= kCapGl30;
    if (gl.major > 4 || (gl.major == 4 && gl.minor >= 3)) c |= kCapGl43;
    if (icontains(gl.renderer, "zink")) c |= kCapZink;
    if (icontains(gl.renderer, "llvmpipe") || icontains(gl.renderer, "softpipe") ||
        icontains(gl.renderer, "swiftshader") || icontains(gl.renderer, "software rasterizer") ||
        icontains(gl.renderer, "lavapipe") || icontains(gl.renderer, "GDI Generic"))
        c |= kCapSoftware;
    if (icontains(gl.renderer, "adreno") || icontains(gl.renderer, "mali") || icontains(gl.renderer, "powervr") ||
        icontains(gl.renderer, "turnip") || icontains(gl.renderer, "panfrost") || icontains(gl.renderer, "xclipse"))
        c |= kCapMobile;
    return c;
}

OpenGLBackend::OpenGLBackend(const GlInfo& gl) : caps_(gl_caps(gl)) {
    std::snprintf(detail_, sizeof(detail_), "%s", (caps_ & kCapZink) ? "Zink" : "");
}

std::uint32_t OpenGLBackend::allowed(std::uint32_t req, char* why, std::size_t cap) const {
    std::uint32_t ok = req;
    auto off = [&](std::uint32_t f, const char* reason) {
        if (!(ok & f)) return;
        ok &= ~f;
        append_reason(why, cap, feature_name(f), reason);
    };
    if (!(caps_ & kCapGl30)) {
        off(kFeatRenderScale, "OpenGL 3.0 gerekli");
        off(kFeatCas, "OpenGL 3.0 gerekli");
    }
    if (!(caps_ & (kCapGl43 | kCapGlCopyImage))) off(kFeatFrameGen, "OpenGL 4.3 ya da ARB_copy_image gerekli");
    if (!(caps_ & (kCapGl43 | kCapGlCompute))) off(kFeatHiZ, "OpenGL 4.3 ya da ARB compute gerekli");
    if (caps_ & kCapSoftware) {
        off(kFeatFrameGen, "yazilim cizicide kazanc yok");
        off(kFeatHiZ, "yazilim cizicide kazanc yok");
    }
    return ok;
}

} // namespace hybrid::gfx
