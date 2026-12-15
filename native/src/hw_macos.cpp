// hw_macos.cpp — v7.0 hw.h'nin macOS karşılığı (Apple Silicon arm64 + Intel x86_64).
// Öncelik: render thread'ine QoS USER_INTERACTIVE (macOS'ta nice yerine önerilen yol; yetki istemez, P çekirdeklerini
// tercih ettirir). Zamanlayıcı çözünürlüğü, EcoQoS ve çekirdek kilidi macOS'ta karşılıksız.
// GL: Minecraft (LWJGL/GLFW) OpenGL.framework'ü zaten yüklemiştir; CGL ile geçerli bağlam okunur, yeni yükleme yok.
#include "hw.h"

#include <dlfcn.h>
#include <pthread.h>
#include <pthread/qos.h>

#include <cstring>

namespace hybrid {
namespace {

bool        g_qosSet = false;
qos_class_t g_origQos = QOS_CLASS_UNSPECIFIED;
int         g_origRel = 0;

void write_text(std::uint8_t* shared, std::size_t capacity, const char* s) {
    std::size_t n = s ? std::strlen(s) : 0;
    if (n > capacity - 4) n = capacity - 4;
    std::memcpy(shared + 4, s, n);
    const std::int32_t len = static_cast<std::int32_t>(n);
    std::memcpy(shared, &len, sizeof(len));
}

constexpr const char* kOpenGL = "/System/Library/Frameworks/OpenGL.framework/OpenGL";
constexpr unsigned int kGlRenderer = 0x1F01;
constexpr int kCglSwapInterval = 222;  // kCGLCPSwapInterval

} // namespace

int hw_boost() {
    int mask = 0;
    qos_class_t cur = QOS_CLASS_UNSPECIFIED;
    int rel = 0;
    if (pthread_get_qos_class_np(pthread_self(), &cur, &rel) == 0 &&
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0) {
        g_origQos = cur, g_origRel = rel, g_qosSet = true;
        mask |= kHwThreadPrio;
    }
    return mask;
}

int hw_restore() {
    int mask = 0;
    if (g_qosSet) {
        const qos_class_t back = g_origQos == QOS_CLASS_UNSPECIFIED ? QOS_CLASS_DEFAULT : g_origQos;
        if (pthread_set_qos_class_self_np(back, g_origRel) == 0) mask |= kHwThreadPrio;
        g_qosSet = false;
    }
    return mask;
}

int render_probe(std::uint8_t* shared, std::size_t capacity, bool vsyncOff) {
    if (!shared || capacity <= 4) return -3;
    void* gl = dlopen(kOpenGL, RTLD_LAZY | RTLD_NOLOAD);
    if (!gl) return -1;
    using CurCtxFn = void* (*)();
    using GetStrFn = const unsigned char* (*)(unsigned int);
    using GetParFn = int (*)(void*, int, int*);
    using SetParFn = int (*)(void*, int, const int*);
    auto curCtx = reinterpret_cast<CurCtxFn>(dlsym(gl, "CGLGetCurrentContext"));
    auto getStr = reinterpret_cast<GetStrFn>(dlsym(gl, "glGetString"));
    auto getPar = reinterpret_cast<GetParFn>(dlsym(gl, "CGLGetParameter"));
    auto setPar = reinterpret_cast<SetParFn>(dlsym(gl, "CGLSetParameter"));
    void* ctx = curCtx ? curCtx() : nullptr;
    if (!ctx) {
        dlclose(gl);
        return -1;
    }
    if (!getStr) {
        dlclose(gl);
        return -2;
    }
    const unsigned char* r = getStr(kGlRenderer);
    write_text(shared, capacity, r ? reinterpret_cast<const char*>(r) : "?");
    int interval = 0;
    if (getPar) getPar(ctx, kCglSwapInterval, &interval);
    if (vsyncOff && interval != 0 && setPar) {
        const int zero = 0;
        if (setPar(ctx, kCglSwapInterval, &zero) == 0 && getPar) getPar(ctx, kCglSwapInterval, &interval);
    }
    dlclose(gl);  // NOLOAD ile açıldı: yalnızca referans sayısı düşer, framework yüklü kalır
    return interval;
}

} // namespace hybrid
