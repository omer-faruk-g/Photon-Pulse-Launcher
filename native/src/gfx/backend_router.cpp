// backend_router.cpp — oyunun bildirdiği çiziciye göre OpenGLBackend ya da VulkanBackend seçer, özellik kapılarını
// uygular ve sonucu JSON olarak yazar (hybridengine/backend.json, launcher --gfx-probe). Tahsis yok.
#include "backend_impl.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace hybrid::gfx {

Selection select_backend(Kind kind, std::uint32_t requested, const GlInfo& gl, const ProbeResult* probe,
                         const char* deviceName) {
    Selection s;
    s.kind = kind;
    s.requested = requested & kAllFeatures;
    if (kind == Kind::Vulkan || kind == Kind::VulkanMod) {
        const ProbeResult none{};
        VulkanBackend b(kind, probe ? *probe : none, deviceName);
        s.caps = b.caps();
        s.allowed = b.allowed(s.requested, s.why, sizeof(s.why));
        std::snprintf(s.name, sizeof(s.name), "%s", b.name());
        std::snprintf(s.detail, sizeof(s.detail), "%s", b.detail());
    } else if (kind == Kind::OpenGL) {
        OpenGLBackend b(gl);
        s.caps = b.caps();
        s.allowed = b.allowed(s.requested, s.why, sizeof(s.why));
        std::snprintf(s.name, sizeof(s.name), "%s", b.name());
        std::snprintf(s.detail, sizeof(s.detail), "%s", b.detail());
    } else {
        // Çizici bilinmiyor: hiçbir çizim özelliği açılmaz (güvenli taraf).
        std::snprintf(s.name, sizeof(s.name), "?");
        s.allowed = s.requested & (kFeatPlayerCull | kFeatZoom);
        for (std::uint32_t f = 1; f <= kFeatHiZ; f <<= 1)
            if (s.requested & f) append_reason(s.why, sizeof(s.why), feature_name(f), "cizici bilinmiyor");
    }
    return s;
}

namespace {

// Sınırlı yazıcı: taşarsa ok=false olur, sonraki yazmalar yok sayılır.
struct Out {
    char* p;
    std::size_t cap, n = 0;
    bool ok = true;
    void raw(const char* fmt, ...) {
        if (!ok) return;
        va_list ap;
        va_start(ap, fmt);
        const int w = std::vsnprintf(p + n, cap - n, fmt, ap);
        va_end(ap);
        if (w < 0 || static_cast<std::size_t>(w) >= cap - n) ok = false;
        else n += static_cast<std::size_t>(w);
    }
    void str(const char* s) {  // JSON dizi: " \ ve kontrol karakterleri kaçışlanır
        raw("\"");
        for (const unsigned char* c = reinterpret_cast<const unsigned char*>(s); ok && *c; ++c) {
            if (*c == '"' || *c == '\\') raw("\\%c", *c);
            else if (*c < 0x20) raw("\\u%04x", *c);
            else raw("%c", *c);
        }
        raw("\"");
    }
};

void ver(Out& o, const char* key, std::uint32_t v) {
    o.raw(",\"%s\":\"%u.%u.%u\"", key, vk::version_major(v), vk::version_minor(v), vk::version_patch(v));
}

} // namespace

int selection_json(const Selection& s, char* out, std::size_t cap) {
    if (!out || cap == 0) return -1;
    Out o{out, cap};
    o.raw("{\"backend\":");
    o.str(s.name);
    o.raw(",\"kind\":%d,\"detail\":", static_cast<int>(s.kind));
    o.str(s.detail);
    o.raw(",\"caps\":%u,\"requested\":%u,\"allowed\":%u,\"disabled\":[", s.caps, s.requested, s.allowed);
    const char* line = s.why;
    bool first = true;
    while (*line) {
        const char* end = std::strchr(line, '\n');
        const std::size_t len = end ? static_cast<std::size_t>(end - line) : std::strlen(line);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%.*s", static_cast<int>(len), line);
        if (!first) o.raw(",");
        o.str(buf);
        first = false;
        line += len + (end ? 1 : 0);
    }
    o.raw("]}");
    if (!o.ok) {
        out[0] = 0;
        return -1;
    }
    return static_cast<int>(o.n);
}

const char* hybrid_text(std::uint32_t b) {
    if (!(b & kHybVk12)) return "Vulkan 1.2 yok";
    if (!(b & kHybExtMemory)) return "dis bellek (GL paylasimi) yok";
    if (!(b & kHybExtSemaphore)) return "hazir (semafor yok: CPU citi, yavas)";
    return (b & kHybTransferQueue) ? "hazir (ayri Transfer kuyrugu)" : "hazir";
}

int probe_json(const ProbeResult& p, char* out, std::size_t cap) {
    if (!out || cap == 0) return -1;
    Out o{out, cap};
    o.raw("{\"status\":%d,\"statusText\":", p.status);
    o.str(probe_status_text(p.status));
    o.raw(",\"devices\":%d", p.deviceCount);
    if (p.status == kProbeOk) {
        const DeviceInfo& d = p.best;
        ver(o, "instanceApi", p.instanceApi);
        o.raw(",\"device\":");
        o.str(d.name);
        ver(o, "api", d.api);
        o.raw(",\"vendor\":%u,\"deviceId\":%u,\"type\":%u,\"driverId\":%u,\"driverVersion\":%u,\"driver\":",
              d.vendor, d.device, d.type, d.driverId, d.driverVersion);
        o.str(d.driverId ? driver_id_name(d.driverId) : "");
        o.raw(",\"driverInfo\":");
        o.str(d.driverInfo);
        o.raw(",\"caps\":%u,\"software\":%s", d.caps, (d.caps & kCapSoftware) ? "true" : "false");
        o.raw(",\"hybrid\":%u,\"hybridOk\":%s,\"hybridText\":", d.hybrid,
              (d.hybrid & kHybRequired) == kHybRequired && !(d.caps & kCapSoftware) ? "true" : "false");
        o.str((d.caps & kCapSoftware) ? "yazilim surucusu" : hybrid_text(d.hybrid));
    }
    o.raw("}");
    if (!o.ok) {
        out[0] = 0;
        return -1;
    }
    return static_cast<int>(o.n);
}

} // namespace hybrid::gfx
