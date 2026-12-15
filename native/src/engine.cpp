// engine.cpp — JNI giriş noktaları (Java: com.hybridengine.NativeBridge).
// Java ile veri alışverişi yalnızca Direct ByteBuffer üzerinden: kopya yok, JNI string yok.
#include <jni.h>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

#include <cstdint>
#include <cstring>
#include <cwchar>

#include "bgthrottle.h"
#include "controller.h"
#include "cull.h"
#include "cull_mt.h"
#include "hw.h"
#include "lua_bridge.h"
#include "ring.h"

extern "C" {

// int init(ByteBuffer shared): paylaşılan belleği bağlar, LuaJIT'i başlatır.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_init(JNIEnv* env, jclass, jobject shared) {
    auto* ptr = static_cast<std::uint8_t*>(env->GetDirectBufferAddress(shared));
    const jlong cap = env->GetDirectBufferCapacity(shared);
    if (!ptr || cap <= static_cast<jlong>(hybrid::kHudHeader)) return -2;  // direct değil ya da çok küçük
    return hybrid::lua_boot(ptr, static_cast<std::size_t>(cap));
}

// int cpuPath(): 1 = AVX2+FMA culling, 2 = NEON (ARM64), 0 = skaler yol.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_cpuPath(JNIEnv*, jclass) {
    return hybrid::cull_path();
}

// int cull(frustum[128B], boxes[6 x stride float, SoA], count, mask[(count+7)/8 B])
// Tüm buffer'lar direct ve 64 bayt hizalı olmalı (NativeBridge.allocateAligned). Kopya yok.
// Dönüş: >=0 görünürlük maskesine yazılan bayt sayısı, <0 hata kodu.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_cull(JNIEnv* env, jclass, jobject frustum,
                                                               jobject boxes, jint count, jobject mask) {
    auto* f = static_cast<const std::uint8_t*>(env->GetDirectBufferAddress(frustum));
    auto* b = static_cast<float*>(env->GetDirectBufferAddress(boxes));
    auto* m = static_cast<std::uint8_t*>(env->GetDirectBufferAddress(mask));
    if (!f || !b || !m || count < 0) return -1;
    if (((reinterpret_cast<std::uintptr_t>(f) | reinterpret_cast<std::uintptr_t>(b)) & 63) != 0) return -3;
    if (env->GetDirectBufferCapacity(frustum) < static_cast<jlong>(sizeof(hybrid::Frustum))) return -4;

    // Eksen dizisi uzunluğu buffer kapasitesinden çıkar; 16 float (64 B) katı olmalı ki her dizi hizalı kalsın.
    const jlong stride = env->GetDirectBufferCapacity(boxes) / (hybrid::kAxisCount * 4);
    const jlong maskBytes = (static_cast<jlong>(count) + 7) / 8;
    if ((stride & 15) != 0 || count > stride) return -5;
    if (env->GetDirectBufferCapacity(mask) < maskBytes) return -6;

    const float* const soa[hybrid::kAxisCount] = {b, b + stride, b + 2 * stride,
                                                  b + 3 * stride, b + 4 * stride, b + 5 * stride};
    // v6.3: büyük listeler (yüksek görüş mesafesi) çok çekirdekte; sonuç tek çekirdekle bit bit aynı.
    hybrid::cull_mt(hybrid::cull_best(), *reinterpret_cast<const hybrid::Frustum*>(f), soa,
                    static_cast<std::uint32_t>(count), m);
    return static_cast<jint>(maskBytes);
}

// Her kayıt tipinin son değeri (test/teşhis; oyunda halkayı kontrolcü tüketir). Yalnızca ringDrain'in thread'i yazar.
constexpr int kRingTypes = 16;
static double g_ringLast[kRingTypes];

// int ringDrain(ByteBuffer ring): yayınlanmış tüm kayıtları tüketir. Dönüş: tüketilen kayıt sayısı, <0 hata.
// Durum (tail) buffer'ın içinde; native tarafta halka başına durum tutulmaz.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_ringDrain(JNIEnv* env, jclass, jobject ring) {
    hybrid::SpscRing r(static_cast<std::uint8_t*>(env->GetDirectBufferAddress(ring)),
                       static_cast<std::size_t>(env->GetDirectBufferCapacity(ring)));
    if (!r.valid()) return -1;
    const std::uint32_t n = r.drain([](const hybrid::RingRecord& rec) {
        if (static_cast<std::uint32_t>(rec.type) < kRingTypes) g_ringLast[rec.type] = rec.value;
    });
    return static_cast<jint>(n);
}

// double ringLast(int type): o tipin son tüketilen değeri (ringDrain ile aynı thread'den çağır).
JNIEXPORT jdouble JNICALL Java_com_hybridengine_NativeBridge_ringLast(JNIEnv*, jclass, jint type) {
    return static_cast<std::uint32_t>(type) < kRingTypes ? g_ringLast[type] : 0.0;
}

// int controllerStart(ByteBuffer ring, ByteBuffer state): controller.lua'yı yükler, worker thread'ini başlatır.
// Bundan sonra halkanın tek tüketicisi worker'dır: ringDrain aynı halka için çağrılmamalı.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_controllerStart(JNIEnv* env, jclass, jobject ring,
                                                                          jobject state) {
    const int rc = hybrid::controller_attach(
        static_cast<std::uint8_t*>(env->GetDirectBufferAddress(ring)),
        static_cast<std::size_t>(env->GetDirectBufferCapacity(ring)),
        static_cast<std::uint8_t*>(env->GetDirectBufferAddress(state)),
        static_cast<std::size_t>(env->GetDirectBufferCapacity(state)));
    return rc != 0 ? rc : hybrid::controller_run();
}

// void controllerStop(): worker'ı durdurur ve bekler.
JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_controllerStop(JNIEnv*, jclass) {
    hybrid::controller_stop();
}

// int hwBoost(): süreç/thread önceliği, çekirdek ipucu, güç kısıtlaması, zamanlayıcı. Render thread'inden çağır.
// Dönüş: başarılı adımların bit maskesi (hw.h).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_hwBoost(JNIEnv*, jclass) {
    return hybrid::hw_boost();
}

// int renderProbe(ByteBuffer out, boolean vsyncOff): GL_RENDERER'ı out'a yazar, gerekirse swap interval'i 0'a çeker.
// GL bağlamı olan Render thread'inden çağrılmalı. Dönüş: >=0 swap interval, <0 hata.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_renderProbe(JNIEnv* env, jclass, jobject out,
                                                                      jboolean vsyncOff) {
    return hybrid::render_probe(static_cast<std::uint8_t*>(env->GetDirectBufferAddress(out)),
                                static_cast<std::size_t>(env->GetDirectBufferCapacity(out)), vsyncOff != 0);
}

#ifdef _WIN32
constexpr jsize kPathCap = MAX_PATH;
// JNI String -> sıfır sonlu UTF-16 (Windows'ta jchar == wchar_t). Sığmazsa kırpar. Yalnızca açılışta kullanılır.
static void copy_jstring(JNIEnv* env, jstring s, wchar_t* out, jsize cap) {
    out[0] = 0;
    if (!s) return;
    jsize n = env->GetStringLength(s);
    if (n > cap - 1) n = cap - 1;
    env->GetStringRegion(s, 0, n, reinterpret_cast<jchar*>(out));
    out[n] = 0;
}
#else
constexpr jsize kPathCap = 4096;
// JNI String -> sıfır sonlu (değiştirilmiş) UTF-8. Sığmazsa boş bırakır (yarım yol/ad kullanılmasın).
// GetStringUTFChars JVM içinde tahsis eder: yalnızca açılışta çağrılır.
static void copy_jstring(JNIEnv* env, jstring s, char* out, jsize cap) {
    out[0] = 0;
    if (!s) return;
    const char* c = env->GetStringUTFChars(s, nullptr);
    if (!c) return;
    const std::size_t n = std::strlen(c);
    if (n < static_cast<std::size_t>(cap)) std::memcpy(out, c, n + 1);
    env->ReleaseStringUTFChars(s, c);
}
#endif

// int bgStart(String eco, String suspend, String statePath, ByteBuffer state): listeleri ayrıştırır, önceki çalışmadan
// (çökme) kalan kısılmış süreçleri geri alır, ön plan izleme thread'ini başlatır. state: ctlState (sayaçlar 52/56).
// Dönüş: <0 hata; aksi halde (geri alınan << 8) | kabul edilen ad sayısı.
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_bgStart(JNIEnv* env, jclass, jstring eco, jstring suspend,
                                                                  jstring statePath, jobject state) {
    static hybrid::bg_char ecoW[2048], suspW[2048], pathW[kPathCap];
    copy_jstring(env, eco, ecoW, 2048);
    copy_jstring(env, suspend, suspW, 2048);
    copy_jstring(env, statePath, pathW, kPathCap);
    auto* st = state ? static_cast<std::uint8_t*>(env->GetDirectBufferAddress(state)) : nullptr;
    if (st && env->GetDirectBufferCapacity(state) < static_cast<jlong>(hybrid::kControllerStateBytes)) return -3;
    const int accepted = hybrid::bg_configure(ecoW, suspW, pathW);
    const int recovered = hybrid::bg_recover();
    const int rc = hybrid::bg_start(st ? st + hybrid::kCtlBgThrottled : nullptr);
    if (rc < 0) return rc;
    return (recovered << 8) | (accepted & 0xFF);
}

// int createShortcut(String target, String workDir, String name): masaüstüne <name>.lnk (COM IShellLinkW; PowerShell
// ya da betik çağrısı yok). Kurulumda bir kez. Dönüş: 0 başarı, aksi halde HRESULT; Linux'ta -100 (Java .desktop yazar).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_createShortcut(JNIEnv* env, jclass, jstring target,
                                                                         jstring workDir, jstring name) {
#ifdef _WIN32
    static wchar_t t[kPathCap], w[kPathCap], n[128], lnk[kPathCap * 2];
    copy_jstring(env, target, t, kPathCap);
    copy_jstring(env, workDir, w, kPathCap);
    copy_jstring(env, name, n, 128);
    if (!t[0] || !n[0]) return -1;
    // v6.2: kısayol adı masaüstü dışına yol taşıyamaz (..\, \, /, :, aygıt karakterleri).
    for (const wchar_t* c = n; *c; ++c)
        if (*c < 0x20 || std::wcschr(L"\\/:*?\"<>|", *c)) return -2;
    if (n[0] == L'.') return -2;
    PWSTR desk = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desk);
    if (FAILED(hr)) return static_cast<jint>(hr);
    _snwprintf(lnk, kPathCap * 2 - 1, L"%ls\\%ls.lnk", desk, n);
    lnk[kPathCap * 2 - 1] = 0;
    CoTaskMemFree(desk);
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // RPC_E_CHANGED_MODE: zaten MTA, sorun değil
    IShellLinkW* sl = nullptr;
    hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl));
    if (SUCCEEDED(hr)) {
        sl->SetPath(t);
        sl->SetWorkingDirectory(w);
        sl->SetDescription(L"HybridEngine başlatıcısı");
        sl->SetIconLocation(t, 0);
        IPersistFile* pf = nullptr;
        hr = sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf));
        if (SUCCEEDED(hr)) {
            hr = pf->Save(lnk, TRUE);
            pf->Release();
        }
        sl->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return SUCCEEDED(hr) ? 0 : static_cast<jint>(hr);
#else
    (void)env, (void)target, (void)workDir, (void)name;
    return -100;
#endif
}

// void bgStop(): izleme thread'ini durdurur, tüm kısılmış/askıdaki süreçleri geri alır.
// v7.1 pil bekçisi: Windows GetSystemPowerStatus. Dönüş: (prizde ? 1 : 0) << 8 | yüzde; -1 bilinmiyor (masaüstü,
// pil yok ya da Windows dışı: Linux'ta Java /sys/class/power_supply'ı kendisi okur).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_powerStatus(JNIEnv*, jclass) {
#ifdef _WIN32
    SYSTEM_POWER_STATUS ps{};
    if (!GetSystemPowerStatus(&ps) || ps.BatteryFlag == 128 || ps.BatteryFlag == 255 || ps.BatteryLifePercent > 100)
        return -1;  // 128: pil yok, 255: bilinmiyor
    return ((ps.ACLineStatus == 1 ? 1 : 0) << 8) | ps.BatteryLifePercent;
#else
    return -1;
#endif
}

JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_bgStop(JNIEnv*, jclass) {
    hybrid::bg_stop();
}

// int shutdown(): önce kontrolcüyü, sonra Lua durumunu kapatır, OS ayarlarını geri bırakır;
// Java buffer'ları GC'ye bırakmadan önce çağrılmalı. Dönüş: hw_restore maskesi (geri bırakılan adımlar).
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_shutdown(JNIEnv*, jclass) {
    hybrid::bg_stop();
    hybrid::controller_stop();
    hybrid::lua_shutdown();
    return hybrid::hw_restore();
}

// Launcher bekçisi için (LoadLibrary + GetProcAddress, JNI yok): oyun sert çöktüyse durum dosyasındaki askıya
// alınmış / kısılmış süreçleri geri alır. Dönüş: geri alınan süreç sayısı. Bu süreçte başka bg_* kullanılmamalı.
#ifdef _WIN32
__declspec(dllexport) int hybrid_bg_recover(const wchar_t* statePath) {
    if (!statePath || !statePath[0]) return 0;
    hybrid::bg_configure(L"", L"", statePath);
    return hybrid::bg_recover();
}
#endif

// Süreç çıkışı (System.exit, CLIENT_STOPPING atlandıysa): askıdaki süreçler donuk kalmasın.
// Süreç zorla öldürülürse (TerminateProcess / SIGKILL) burası çalışmaz: bir sonraki bgStart durum dosyasından geri alır.
#ifdef _WIN32
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_DETACH) hybrid::bg_emergency_restore();
    return TRUE;
}
#endif

} // extern "C"

#ifndef _WIN32
__attribute__((destructor)) static void hybrid_unload() {
    hybrid::bg_emergency_restore();
}
#endif
