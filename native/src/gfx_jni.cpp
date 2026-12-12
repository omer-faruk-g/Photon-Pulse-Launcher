// gfx_jni.cpp — v5.0 grafik arka ucu JNI girişi (Java: com.hybridengine.NativeBridge.gfxSelect).
// Oyun başında bir kez, çizim dışı bir thread'den çağrılır; kare başına maliyeti yoktur.
#include <jni.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gfx/backend_impl.h"

namespace {

// JNI String -> sıfır sonlu (değiştirilmiş) UTF-8, sığmazsa kırpılır.
void utf(JNIEnv* env, jstring s, char* out, std::size_t cap) {
    out[0] = 0;
    if (!s) return;
    const char* c = env->GetStringUTFChars(s, nullptr);
    if (!c) return;
    std::snprintf(out, cap, "%s", c);
    env->ReleaseStringUTFChars(s, c);
}

} // namespace

extern "C" {

// int gfxSelect(kind, requested, glMajor, glMinor, glExtra, glRenderer, deviceName, probeVulkan, out)
// kind: 1 OpenGL, 2 Vulkan (26.4+), 3 VulkanMod. probeVulkan: oyun zaten Vulkan'da çalışıyorsa sürücü yoklanır
// (OpenGL'de asla: bozuk bir Vulkan sürücüsü OpenGL oyununu düşürmesin). out: direct buffer, UTF-8 JSON
// {"backend":..,"allowed":..,"disabled":[..],"probe":{..}} sıfır sonlu yazılır.
// Dönüş: izin verilen özellik maskesi (>=0) ya da hata (<0: -1 buffer yok, -2 sığmadı).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_gfxSelect(JNIEnv* env, jclass, jint kind, jint requested,
                                                                    jint glMajor, jint glMinor, jint glExtra,
                                                                    jstring glRenderer, jstring deviceName,
                                                                    jboolean probeVulkan, jobject out) {
    using namespace hybrid::gfx;
    auto* buf = static_cast<char*>(env->GetDirectBufferAddress(out));
    const jlong cap = env->GetDirectBufferCapacity(out);
    if (!buf || cap < 64) return -1;
    char renderer[256], device[256];
    utf(env, glRenderer, renderer, sizeof(renderer));
    utf(env, deviceName, device, sizeof(device));

    GlInfo gl;
    gl.major = glMajor, gl.minor = glMinor, gl.renderer = renderer;
    gl.extra = static_cast<std::uint32_t>(glExtra);
    const Kind k = (kind >= 0 && kind <= 3) ? static_cast<Kind>(kind) : Kind::Unknown;
    ProbeResult probe;
    const bool doProbe = probeVulkan && (k == Kind::Vulkan || k == Kind::VulkanMod);
    if (doProbe) probe = vk_probe(nullptr);
    const Selection s = select_backend(k, static_cast<std::uint32_t>(requested), gl, doProbe ? &probe : nullptr,
                                       device);

    const std::size_t c = static_cast<std::size_t>(cap);
    int n = selection_json(s, buf, c);
    if (n < 0) return -2;
    if (doProbe) {  // "...]}" -> "...],"probe":{...}}"
        char pj[2048];
        const int m = probe_json(probe, pj, sizeof(pj));
        if (m < 0) return -2;
        const int w = std::snprintf(buf + n - 1, c - static_cast<std::size_t>(n - 1), ",\"probe\":%s}", pj);
        if (w < 0 || static_cast<std::size_t>(w) >= c - static_cast<std::size_t>(n - 1)) return -2;
    }
    return static_cast<jint>(s.allowed);
}

} // extern "C"
