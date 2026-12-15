// vkt_jni.cpp — v7.1 hibrit Vulkan arazi hattı JNI girişi (Java: com.hybridengine.NativeBridge.vkt*).
// Tüm çağrılar render thread'inden (GL bağlamı geçerli). Tek motor nesnesi; init başarısızsa diğer çağrılar
// hata döner ve Java tarafı Sodium'un kendi çizimine geri döner.
#include <jni.h>

#include <cstdio>
#include <cstring>
#include <memory>

#include "gl_interop.h"
#include "renderer.h"

namespace {

using namespace hybrid::vkt;

struct Engine {
    Renderer r;
    GlInterop gl;
    bool headless = false;
    bool atlasImported = false;
    int frames = 0;
    char cacheDir[1024] = {};
};
std::unique_ptr<Engine> g_engine;

// vktFrame parametre tamponu (Java VktFrame ile aynı yerleşim, yerel bayt sırası):
constexpr int kOffMvp = 0;      // 16 float
constexpr int kOffCam = 64;     // 3 double
constexpr int kOffFogColor = 88;   // 4 float
constexpr int kOffFog = 104;    // 4 float
constexpr int kOffShade = 120;  // 6 float
constexpr int kOffSize = 144;   // 2 int: genişlik, yükseklik
constexpr int kOffFlags = 152;  // int: 1 Hi-Z, 2 GPU eleme
constexpr int kFrameBytes = 160;

// vktStats çıktı yerleşimi: 0 bölüm, 4 görünür, 8 frustum, 12 Hi-Z, 16 kompakt çizim, 20 geniş çizim (int),
// 24 kompakt yüz, 32 geniş yüz (long), 40 GPU ms (double), 48 havuz kullanılan, 52 havuz (birim, int),
// 56 VRAM bütçe, 64 VRAM kullanım (long), 72 kare (long). Toplam 80.
constexpr int kStatsBytes = 80;

void utf(JNIEnv* env, jstring s, char* out, std::size_t cap) {
    out[0] = 0;
    if (!s) return;
    const char* c = env->GetStringUTFChars(s, nullptr);
    if (!c) return;
    std::snprintf(out, cap, "%s", c);
    env->ReleaseStringUTFChars(s, c);
}

template <typename T>
T rd(const std::uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}
template <typename T>
void wr(std::uint8_t* p, int off, T v) {
    std::memcpy(p + off, &v, sizeof(T));
}

int write_status(JNIEnv* env, jobject out, const Status& st, bool semaphores, const char* glWhy) {
    auto* buf = static_cast<char*>(env->GetDirectBufferAddress(out));
    const jlong cap = env->GetDirectBufferCapacity(out);
    if (!buf || cap < 64) return -1;
    char dev[256];
    std::size_t j = 0;
    for (const char* c = st.device; *c && j + 1 < sizeof(dev); ++c)  // JSON için güvenli ad
        if (*c != '"' && *c != '\\' && static_cast<unsigned char>(*c) >= 0x20) dev[j++] = *c;
    dev[j] = 0;
    const int n = std::snprintf(buf, static_cast<std::size_t>(cap),
        "{\"code\":%d,\"why\":\"%s\",\"gl\":\"%s\",\"device\":\"%s\",\"api\":\"%u.%u\",\"transferQueue\":%s,"
        "\"semaphores\":%s,\"software\":%s,\"vramBudget\":%llu,\"vramUsage\":%llu,\"cache\":%d,\"pipelineMs\":%.2f,"
        "\"poolMB\":%u}",
        st.code, init_code_text(st.code), glWhy, dev, VK_API_VERSION_MAJOR(st.api), VK_API_VERSION_MINOR(st.api),
        st.transferQueue ? "true" : "false", semaphores ? "true" : "false", st.software ? "true" : "false",
        static_cast<unsigned long long>(st.vramBudget), static_cast<unsigned long long>(st.vramUsage),
        st.cacheStatus, st.pipelineMs, st.poolBytes >> 20U);
    return (n < 0 || n >= cap) ? -2 : 0;
}

} // namespace

extern "C" {

// int vktInit(long glGetProcAddress, String cacheDir, int flags, ByteBuffer outJson)
// flags: 1 = GL semaforu olsa da CPU çiti kullan (teşhis), 2 = CPU (yazılım) Vulkan sürücüsüne izin ver.
// Dönüş: 0 hazır, >0 renderer.h InitCode, -1/-2 çıktı tamponu, -3 GL paylaşımı yok.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktInit(JNIEnv* env, jclass, jlong getProc, jstring cacheDir,
                                                                   jint flags, jobject out) {
    g_engine.reset();
    auto e = std::make_unique<Engine>();
    utf(env, cacheDir, e->cacheDir, sizeof(e->cacheDir));
    std::uint8_t uuid[16] = {};
    bool glSem = false;
    char why[256] = {};
    Status st;
    if (!e->gl.init(reinterpret_cast<GetProcFn>(static_cast<std::intptr_t>(getProc)), uuid, glSem, why, sizeof(why))) {
        st.code = kErrNoInterop;
        write_status(env, out, st, false, why);
        return -3;
    }
    const bool useSem = glSem && !(flags & 1);
    Config cfg;
    cfg.cacheDir = e->cacheDir[0] ? e->cacheDir : nullptr;
    cfg.deviceUuid = uuid;
    cfg.exportImages = true;
    cfg.exportSemaphores = useSem;
    cfg.preferSoftware = (flags & 2) != 0;
    cfg.engineVersion = (7U << 22) | (1U << 12);
    const int rc = e->r.init(cfg, st);
    if (rc != kOk) {
        write_status(env, out, st, useSem, why);
        return rc;
    }
    // Hedef görüntüler ilk vktFrame'de (boyut belli olunca), atlas vktAtlas'ta içe aktarılır.
    if (useSem && !e->gl.import_semaphores(e->r, why, sizeof(why))) {
        st.code = kErrNoInterop;
        write_status(env, out, st, useSem, why);
        return -3;
    }
    const int w = write_status(env, out, st, useSem, why);
    g_engine = std::move(e);
    return w < 0 ? w : 0;
}

JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_vktShutdown(JNIEnv*, jclass) {
    if (!g_engine) return;
    g_engine->gl.shutdown();  // GL nesneleri önce (bellek nesneleri Vulkan belleğine bağlı)
    g_engine->r.shutdown();   // pipeline önbelleği diske yazılır
    g_engine.reset();
}

// int vktSprites(ByteBuffer uv /*float u0 v0 u1 v1*/, int count, float shrinkU, float shrinkV)
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktSprites(JNIEnv* env, jclass, jobject uv, jint count,
                                                                      jfloat su, jfloat sv) {
    if (!g_engine) return -kErrState;
    const auto* p = static_cast<const float*>(env->GetDirectBufferAddress(uv));
    if (!p || count <= 0 || env->GetDirectBufferCapacity(uv) < static_cast<jlong>(count) * 16) return -kErrArgs;
    return g_engine->r.set_sprites(p, static_cast<std::uint32_t>(count), su, sv);
}

// int vktAtlas(int w, int h, int levels): paylaşılan atlas görüntüsünü hazırlar (gerekirse yeniden içe aktarır).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktAtlas(JNIEnv*, jclass, jint w, jint h, jint levels) {
    if (!g_engine) return -kErrState;
    Engine& e = *g_engine;
    const int r = e.r.ensure_atlas(w, h, levels);
    if (r < 0) return r;
    if (r == 1 || !e.atlasImported) {
        char why[256];
        if (!e.gl.import_atlas(e.r, why, sizeof(why))) return -kErrNoInterop;
        e.atlasImported = true;
    }
    return kOk;
}

// int vktUpload(long key, int ox, int oy, int oz, ByteBuffer data, int nPal, int nCompact, int nWide)
// data: [nPal x u32 palet][8'e hizalı: nCompact x u64][nWide x 2 x u64]
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktUpload(JNIEnv* env, jclass, jlong key, jint ox, jint oy,
                                                                     jint oz, jobject data, jint nPal, jint nC, jint nW) {
    if (!g_engine) return -kErrState;
    if (nPal < 0 || nC < 0 || nW < 0) return -kErrArgs;
    const auto* p = static_cast<const std::uint8_t*>(data ? env->GetDirectBufferAddress(data) : nullptr);
    const jlong cap = data ? env->GetDirectBufferCapacity(data) : 0;
    const jlong cOff = (static_cast<jlong>(nPal) * 4 + 7) & ~7LL;
    const jlong need = cOff + static_cast<jlong>(nC) * 8 + static_cast<jlong>(nW) * 16;
    if ((need > 0 && !p) || cap < need) return -kErrArgs;
    if (reinterpret_cast<std::uintptr_t>(p) & 7U) return -kErrArgs;
    return g_engine->r.upload_section(static_cast<std::uint64_t>(key), ox, oy, oz,
                                      reinterpret_cast<const std::uint32_t*>(p), static_cast<std::uint32_t>(nPal),
                                      reinterpret_cast<const std::uint64_t*>(p + cOff), static_cast<std::uint32_t>(nC),
                                      reinterpret_cast<const std::uint64_t*>(p + cOff + static_cast<jlong>(nC) * 8),
                                      static_cast<std::uint32_t>(nW));
}

JNIEXPORT jboolean JNICALL Java_com_hybridengine_NativeBridge_vktRemove(JNIEnv*, jclass, jlong key) {
    return g_engine && g_engine->r.remove_section(static_cast<std::uint64_t>(key)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_vktClear(JNIEnv*, jclass) {
    if (g_engine) g_engine->r.clear_sections();
}

// int vktFrame(ByteBuffer params, int glAtlas, int glLight, boolean atlasDirty)
// O an bağlı FBO'ya (Sodium'un opak hedefi) Vulkan arazisini bindirir. Dönüş 0 ya da hata (Java hattı kapatır).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktFrame(JNIEnv* env, jclass, jobject params, jint glAtlas,
                                                                    jint glLight, jboolean atlasDirty) {
    if (!g_engine) return -kErrState;
    Engine& e = *g_engine;
    const auto* p = static_cast<const std::uint8_t*>(env->GetDirectBufferAddress(params));
    if (!p || env->GetDirectBufferCapacity(params) < kFrameBytes) return -kErrArgs;
    FrameParams fp;
    std::memcpy(fp.mvp, p + kOffMvp, sizeof(fp.mvp));
    std::memcpy(fp.cam, p + kOffCam, sizeof(fp.cam));
    std::memcpy(fp.fogColor, p + kOffFogColor, sizeof(fp.fogColor));
    std::memcpy(fp.fog, p + kOffFog, sizeof(fp.fog));
    std::memcpy(fp.shade, p + kOffShade, sizeof(fp.shade));
    fp.width = rd<std::int32_t>(p, kOffSize), fp.height = rd<std::int32_t>(p, kOffSize + 4);
    const int flags = rd<std::int32_t>(p, kOffFlags);
    fp.hiz = (flags & 1) != 0, fp.gpuCull = (flags & 2) != 0;
    const int t = e.r.ensure_targets(fp.width, fp.height);
    if (t < 0) return t;
    if (t == 1) {
        char why[256];
        if (!e.gl.import_targets(e.r, why, sizeof(why))) return -kErrNoInterop;
    }
    if (!e.atlasImported) return -kErrState;
    e.gl.before_vulkan(static_cast<std::uint32_t>(glAtlas), static_cast<std::uint32_t>(glLight),
                       atlasDirty || e.frames == 0);
    const int rc = e.r.render(fp);
    if (rc != kOk) return rc;
    e.gl.after_vulkan_composite();
    ++e.frames;
    return kOk;
}

JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktStats(JNIEnv* env, jclass, jobject out) {
    auto* p = static_cast<std::uint8_t*>(env->GetDirectBufferAddress(out));
    if (!p || env->GetDirectBufferCapacity(out) < kStatsBytes) return -kErrArgs;
    std::memset(p, 0, kStatsBytes);
    if (!g_engine) return -kErrState;
    const FrameStats s = g_engine->r.stats();
    wr<std::int32_t>(p, 0, static_cast<std::int32_t>(s.sections));
    wr<std::int32_t>(p, 4, static_cast<std::int32_t>(s.visible));
    wr<std::int32_t>(p, 8, static_cast<std::int32_t>(s.frustumCulled));
    wr<std::int32_t>(p, 12, static_cast<std::int32_t>(s.hizCulled));
    wr<std::int32_t>(p, 16, static_cast<std::int32_t>(s.drawsCompact));
    wr<std::int32_t>(p, 20, static_cast<std::int32_t>(s.drawsWide));
    wr<std::int64_t>(p, 24, static_cast<std::int64_t>(s.facesCompact));
    wr<std::int64_t>(p, 32, static_cast<std::int64_t>(s.facesWide));
    wr<double>(p, 40, s.gpuMs);
    wr<std::int32_t>(p, 48, static_cast<std::int32_t>(s.poolUsedUnits));
    wr<std::int32_t>(p, 52, static_cast<std::int32_t>(s.poolUnits));
    wr<std::int64_t>(p, 56, static_cast<std::int64_t>(g_engine->r.status().vramBudget));
    wr<std::int64_t>(p, 64, static_cast<std::int64_t>(g_engine->r.status().vramUsage));
    wr<std::int64_t>(p, 72, static_cast<std::int64_t>(s.frame));
    return 0;
}

} // extern "C"
