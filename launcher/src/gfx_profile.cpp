// gfx_profile.cpp — bkz. gfx_profile.h.
#include "gfx_profile.h"

#include <algorithm>
#include <cctype>

// Metinler burada çevrilmez; ekranda T(p.reason) ile çevrilir. N() yalnızca dil tablosu toplayıcısına
// (tools/gen_i18n.cmake, T("...") kalıbı) bu metinleri göstermek için var.
#define N_(s) s
#define T(s) N_(s)

namespace hl {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

} // namespace

bool gfx_is_software(const std::string& device) {
    const std::string d = lower(device);
    return has(d, "llvmpipe") || has(d, "swiftshader") || has(d, "softpipe") || has(d, "basic render") ||
           has(d, "lavapipe");
}

bool gfx_is_integrated(const std::string& device) {
    const std::string d = lower(device);
    if (d.empty()) return false;
    if (has(d, "intel")) return !has(d, "arc ") && !has(d, "arc(tm) a") && !has(d, " arc a");  // Arc A-serisi ayrık
    if (has(d, "adreno") || has(d, "mali") || has(d, "powervr") || has(d, "apple m")) return true;
    // AMD APU'lar: "AMD Radeon(TM) Graphics", "Radeon Vega 8", "Radeon 680M/780M/880M".
    if (has(d, "radeon(tm) graphics") || d == "amd radeon graphics" || has(d, "vega 3") || has(d, "vega 6") ||
        has(d, "vega 8") || has(d, "vega 10") || has(d, "vega 11") || has(d, "610m") || has(d, "660m") ||
        has(d, "680m") || has(d, "760m") || has(d, "780m") || has(d, "880m") || has(d, "890m"))
        return true;
    return false;
}

const char* gfx_tier_name(GfxTier t) {
    switch (t) {
    case GfxTier::Low: return T("Düşük");
    case GfxTier::Balanced: return T("Dengeli");
    case GfxTier::High: return T("Yüksek");
    case GfxTier::Ultra: return T("Ultra");
    }
    return T("Dengeli");
}

GfxProfile gfx_profile_pick(const GfxProfileIn& in) {
    GfxProfile p;
    const bool soft = in.software || gfx_is_software(in.device);
    p.integrated = gfx_is_integrated(in.device);
    const long long ramGb = in.ramMb / 1024;

    if (soft) {
        p.tier = GfxTier::Low;
        p.reason = T("Yazılım çizici bulundu (GPU sürücüsü yok ya da devre dışı).");
    } else if (p.integrated) {
        p.tier = (in.cores >= 8 && ramGb >= 16) ? GfxTier::Balanced : GfxTier::Low;
        p.reason = T("Tümleşik ekran kartı: GPU belleği sistem RAM'iyle paylaşılır.");
    } else if (!in.probeOk && in.device.empty()) {
        p.tier = GfxTier::Balanced;
        p.reason = T("Ekran kartı tanınamadı, orta ayar önerildi.");
    } else if (in.cores >= 12 && ramGb >= 24) {
        p.tier = GfxTier::Ultra;
        p.reason = T("Ayrık ekran kartı, çok çekirdekli işlemci ve bol RAM.");
    } else if (in.cores >= 6 && ramGb >= 12) {
        p.tier = GfxTier::High;
        p.reason = T("Ayrık ekran kartı ve yeterli işlemci/RAM.");
    } else {
        p.tier = GfxTier::Balanced;
        p.reason = T("Ayrık ekran kartı, ama işlemci ya da RAM sınırlı.");
    }
    if (ramGb > 0 && ramGb < 8 && p.tier > GfxTier::Low) {
        p.tier = GfxTier::Low;
        p.reason = T("Sistem RAM'i 8 GB'tan az.");
    }
    // v7.0 macOS Güvenli profil: OpenGL 4.1 Core sınırı. Hi-Z (compute + SSBO, GL 4.3) mod tarafında zaten kapanır;
    // öneri en çok Yüksek kademesidir ve gerekçe kullanıcıya bu sınırı söyler.
    if (in.macos && !soft) {
        if (p.tier == GfxTier::Ultra) p.tier = GfxTier::High;
        p.reason = T("macOS: OpenGL en fazla 4.1. Hi-Z ve kare üretimi kapalı kalır, render ölçeği ve CAS açık.");
    }

    // Değerler modun izin verdiği aralıkta (RenderScale 50-100, FrameGen 2-4).
    switch (p.tier) {
    case GfxTier::Low:
        p.viewDistance = 8;
        p.render = {{"render.scale", "75"}, {"render.cas", "true"}, {"render.casSharpness", "0.70"},
                    {"render.lodBias", "auto"}, {"sky.disableStars", "true"}};
        p.engine = {{"framegen.enabled", "false"}, {"present.limit", "auto"}};
        break;
    case GfxTier::Balanced:
        p.viewDistance = 12;
        p.render = {{"render.scale", "90"}, {"render.cas", "true"}, {"render.casSharpness", "0.60"},
                    {"render.lodBias", "auto"}, {"sky.disableStars", "true"}};
        p.engine = {{"framegen.enabled", "false"}, {"present.limit", "auto"}};
        break;
    case GfxTier::High:
        p.viewDistance = 16;
        p.render = {{"render.scale", "100"}, {"render.cas", "false"}, {"render.lodBias", "0"},
                    {"sky.disableStars", "false"}};
        p.engine = {{"framegen.enabled", "false"}, {"present.limit", "auto"}};
        break;
    case GfxTier::Ultra:
        p.viewDistance = 24;
        p.render = {{"render.scale", "100"}, {"render.cas", "false"}, {"render.lodBias", "0"},
                    {"sky.disableStars", "false"}};
        p.engine = {{"framegen.enabled", "false"}, {"present.limit", "auto"}};
        break;
    }
    return p;
}

} // namespace hl
