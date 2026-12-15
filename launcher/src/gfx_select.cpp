// gfx_select.cpp — bkz. gfx_select.h
#include "gfx_select.h"

#include "i18n.h"
#include "json.h"
#include "modscan.h"
#include "versions.h"

namespace hl {

GfxPref gfx_pref_parse(const std::string& s) {
    if (s == "vulkan") return GfxPref::Vulkan;
    if (s == "opengl") return GfxPref::OpenGL;
    return GfxPref::Auto;
}

const char* gfx_pref_str(GfxPref p) {
    switch (p) {
    case GfxPref::Vulkan: return "vulkan";
    case GfxPref::OpenGL: return "opengl";
    default: return "auto";
    }
}

std::string GfxProbe::key() const { return device + "|" + driver + "|" + driverInfo; }

bool gfx_probe_parse(const std::string& json, GfxProbe& out) {
    Json j;
    if (!json_parse(json, j) || j.type != Json::Obj || !j.has("status")) return false;
    out = GfxProbe{};
    out.status = static_cast<int>(j["status"].num(-1));
    out.software = j["software"].type == Json::Bool && j["software"].b;
    out.device = j["device"].str();
    out.driver = j["driver"].str();
    out.api = j["api"].str();
    out.driverInfo = j["driverInfo"].str();
    out.hybridOk = j["hybridOk"].type == Json::Bool && j["hybridOk"].b;
    out.hybridText = j["hybridText"].str();
    return true;
}

std::string gfx_probe_summary(const GfxProbe& p) {
    switch (p.status) {
    case -1: return Ts("Vulkan yoklaması henüz yapılmadı");
    case 0: {
        std::string s = p.device + " (" + (p.driver.empty() ? std::string("Vulkan") : p.driver) + ", Vulkan " + p.api + ")";
        if (p.software) s += Ts(", yazılım sürücü");
        return s;
    }
    case 1: return Ts("Vulkan yok (sistemde Vulkan sürücüsü bulunamadı)");
    case 3: return Ts("Vulkan sürücüsü başlatılamadı");
    case 4: return Ts("Vulkan destekli ekran kartı bulunamadı");
    case 100: return Ts("Vulkan yoklaması çöktü ya da yanıt vermedi (sürücü sorunlu)");
    default: return Ts("Vulkan kullanılamıyor (kod ") + std::to_string(p.status) + ")";
    }
}

const char* gfx_route_name(GfxRoute r) {
    switch (r) {
    case GfxRoute::Vulkan: return "Vulkan";
    case GfxRoute::VulkanMod: return "Vulkan (VulkanMod)";
    default: return "OpenGL";
    }
}

bool gfx_builtin_vulkan(const std::string& mc) { return !mc.empty() && version_cmp(mc, "26.4") >= 0; }

bool gfx_vulkanmod_available(const std::string& mc) { return mc == "1.21.4" || mc == "1.21.11"; }

GfxPlan gfx_plan(GfxPref pref, const std::string& mc, bool home, const GfxProbe& probe, bool vulkanBad, bool hasVulkanMod) {
    GfxPlan p;
    if (home) {  // kurulum profili: HybridEngine 1.21.7, ham OpenGL hattı
        if (pref == GfxPref::Vulkan) p.note = Ts("Bu profil (1.21.7) yalnızca OpenGL ile çalışır.");
        return p;
    }
    if (gfx_builtin_vulkan(mc)) {
        p.writeOptions = true;
        if (pref == GfxPref::OpenGL) return p;
        if (pref == GfxPref::Vulkan) {
            p.route = GfxRoute::Vulkan;
            if (probe.status > 0) p.note = Ts("Vulkan yoklaması başarısız. Oyun açılmazsa Grafik Arka Ucu'nu OpenGL yap.");
            return p;
        }
        // Otomatik: yoklama başarılı, donanım sürücüsü ve daha önce çökmemişse Vulkan.
        if (probe.ok() && !probe.software && !vulkanBad) {
            p.route = GfxRoute::Vulkan;
        } else if (vulkanBad) {
            p.note = Ts("Vulkan bu sürücüde açılışta çökmüştü. Otomatik mod OpenGL kullanıyor.");
        } else if (probe.status == -1) {
            p.route = GfxRoute::Vulkan;  // yoklama henüz bitmedi: Minecraft'ın kendi varsayılanı (Vulkan)
        } else {
            p.note = Ts("Vulkan uygun değil, OpenGL kullanılıyor: ") + gfx_probe_summary(probe);
        }
        return p;
    }
    if (gfx_vulkanmod_available(mc)) {
        if (pref == GfxPref::Vulkan) {
            p.route = GfxRoute::VulkanMod;
            p.vulkanModNeeded = true;
            p.note = Ts("VulkanMod ile Vulkan: HybridEngine çizim özellikleri pasif, HUD ve motor çalışır.");
        } else if (pref == GfxPref::Auto && hasVulkanMod) {
            p.route = GfxRoute::VulkanMod;  // kullanıcı VulkanMod'u kendisi eklemiş: dokunulmaz
        }
        return p;
    }
    if (pref == GfxPref::Vulkan && !mc.empty())
        p.note = Ts("Bu Minecraft sürümü için Vulkan yok (VulkanMod yapısı yok). OpenGL kullanılıyor.");
    return p;
}

// Minecraft 26.4 options.txt anahtarı. 26.4.jar ile doğrulandı (javap, 2026-12-12): Options "preferredGraphicsBackend"
// anahtarını okur/yazar, PreferredGraphicsApi değerleri "default", "opengl", "vulkan" (options.graphicsApi yalnızca çeviri anahtarı).
const char* const kGfxOptionKey = "preferredGraphicsBackend";

const char* gfx_option_value(GfxRoute r) { return r == GfxRoute::OpenGL ? "\"opengl\"" : "\"vulkan\""; }

bool options_set(const fs::path& file, const std::string& key, const std::string& value, bool& changed, std::string& err) {
    changed = false;
    std::string text;
    std::error_code ec;
    if (fs::exists(file, ec) && !read_text(file, text)) {
        err = "options.txt okunamadi";
        return false;
    }
    const std::string want = key + ":" + value;
    std::string out;
    bool found = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        const std::size_t next = end == std::string::npos ? text.size() : end + 1;
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        const bool cr = !line.empty() && line.back() == '\r';
        if (cr) line.pop_back();
        if (line.compare(0, key.size() + 1, key + ":") == 0) {
            if (found) {  // yinelenen satır: kaldır
                changed = true;
                pos = next;
                continue;
            }
            found = true;
            if (line != want) changed = true, line = want;
        }
        out += line + (cr ? "\r\n" : "\n");
        pos = next;
    }
    if (!found) out += want + "\n", changed = true;
    if (!changed) return true;
    fs::create_directories(file.parent_path(), ec);
    if (!write_text(file, out)) {
        changed = false;
        err = "options.txt yazilamadi";
        return false;
    }
    return true;
}

std::vector<std::string> gfx_find_mods(const fs::path& modsDir, const char* modId) {
    std::vector<std::string> out;
    std::error_code ec;
    if (!fs::is_directory(modsDir, ec)) return out;
    for (const ModInfo& m : scan_mods(modsDir))
        if (m.id == modId) out.push_back(m.file);
    return out;
}

} // namespace hl
