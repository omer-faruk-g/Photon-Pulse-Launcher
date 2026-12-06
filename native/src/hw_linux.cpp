// hw_linux.cpp — hw.h'nin Linux karşılığı. Root/CAP_SYS_NICE yoksa öncelik adımı başarısız olur (bit 0 kalır).
// Çekirdek ipucu, güç kısıtlaması ve zamanlayıcı çözünürlüğü Linux'ta karşılıksız (hrtimer zaten µs çözünürlükte).
// GL: GLFW libGL/libGLX'i RTLD_LOCAL ile yükler; semboller global ad alanında olmayabilir, bu yüzden zaten yüklü
// kütüphane RTLD_NOLOAD ile açılır. EGL (yerel Wayland) bağlamı da desteklenir.
#include "hw.h"

#include <dlfcn.h>
#include <sys/resource.h>

#include <cerrno>
#include <cstring>

namespace hybrid {
namespace {

bool g_prioSet  = false;
int  g_origNice = 0;

void write_text(std::uint8_t* shared, std::size_t capacity, const char* s) {
    std::size_t n = s ? std::strlen(s) : 0;
    if (n > capacity - 4) n = capacity - 4;
    std::memcpy(shared + 4, s, n);
    const std::int32_t len = static_cast<std::int32_t>(n);
    std::memcpy(shared, &len, sizeof(len));
}

// Zaten yüklü kütüphanelerden ilkini döner (yeni yükleme yapılmaz).
void* loaded(const char* const* names) {
    for (const char* const* n = names; *n; ++n)
        if (void* h = dlopen(*n, RTLD_LAZY | RTLD_NOLOAD)) return h;
    return nullptr;
}

template <class F>
F sym(void* lib, const char* name) {
    void* p = lib ? dlsym(lib, name) : nullptr;
    if (!p) p = dlsym(RTLD_DEFAULT, name);
    return reinterpret_cast<F>(p);
}

using GetStrFn = const unsigned char* (*)(unsigned int);
constexpr unsigned int kGlRenderer = 0x1F01;

int probe_glx(void* glx, std::uint8_t* shared, std::size_t capacity, bool vsyncOff) {
    using CurCtxFn = void* (*)();
    using ProcFn   = void* (*)(const unsigned char*);
    auto curCtx  = sym<CurCtxFn>(glx, "glXGetCurrentContext");
    auto getProc = sym<ProcFn>(glx, "glXGetProcAddressARB");
    if (!curCtx || !getProc || !curCtx()) return -1;
    auto getStr = reinterpret_cast<GetStrFn>(getProc(reinterpret_cast<const unsigned char*>("glGetString")));
    if (!getStr) return -2;
    const unsigned char* r = getStr(kGlRenderer);
    write_text(shared, capacity, r ? reinterpret_cast<const char*>(r) : "?");

    // Mesa: GLX_MESA_swap_control (oku + yaz). NVIDIA/diğer: GLX_EXT_swap_control (glXQueryDrawable ile oku).
    using GetMesaFn = int (*)();
    using SetMesaFn = int (*)(unsigned int);
    auto getMesa = reinterpret_cast<GetMesaFn>(getProc(reinterpret_cast<const unsigned char*>("glXGetSwapIntervalMESA")));
    auto setMesa = reinterpret_cast<SetMesaFn>(getProc(reinterpret_cast<const unsigned char*>("glXSwapIntervalMESA")));
    if (getMesa) {
        int interval = getMesa();
        if (vsyncOff && interval != 0 && setMesa && setMesa(0) == 0) interval = getMesa();
        return interval;
    }
    using CurDpyFn  = void* (*)();
    using CurDrwFn  = unsigned long (*)();
    using QueryFn   = void (*)(void*, unsigned long, int, unsigned int*);
    using SetExtFn  = void (*)(void*, unsigned long, int);
    auto curDpy = sym<CurDpyFn>(glx, "glXGetCurrentDisplay");
    auto curDrw = sym<CurDrwFn>(glx, "glXGetCurrentDrawable");
    auto query  = sym<QueryFn>(glx, "glXQueryDrawable");
    auto setExt = reinterpret_cast<SetExtFn>(getProc(reinterpret_cast<const unsigned char*>("glXSwapIntervalEXT")));
    if (!curDpy || !curDrw || !query || !setExt) return 0;  // uzantı yok: sürücü yönetiyor
    void* dpy = curDpy();
    const unsigned long drw = curDrw();
    if (!dpy || !drw) return 0;
    constexpr int kGlxSwapInterval = 0x20F1;  // GLX_SWAP_INTERVAL_EXT
    unsigned int interval = 0;
    query(dpy, drw, kGlxSwapInterval, &interval);
    if (vsyncOff && interval != 0) {
        setExt(dpy, drw, 0);
        query(dpy, drw, kGlxSwapInterval, &interval);
    }
    return static_cast<int>(interval);
}

// EGL'de geçerli interval sorgulanamaz: vsyncOff ise 0'a çekilir ve 0 döner, değilse 0 (sürücü yönetiyor).
int probe_egl(void* egl, std::uint8_t* shared, std::size_t capacity, bool vsyncOff) {
    using CurCtxFn = void* (*)();
    using ProcFn   = void* (*)(const char*);
    using CurDpyFn = void* (*)();
    using SwapFn   = unsigned int (*)(void*, int);
    auto curCtx  = sym<CurCtxFn>(egl, "eglGetCurrentContext");
    auto getProc = sym<ProcFn>(egl, "eglGetProcAddress");
    if (!curCtx || !getProc || !curCtx()) return -1;
    auto getStr = reinterpret_cast<GetStrFn>(getProc("glGetString"));
    if (!getStr) return -2;
    const unsigned char* r = getStr(kGlRenderer);
    write_text(shared, capacity, r ? reinterpret_cast<const char*>(r) : "?");
    auto curDpy = sym<CurDpyFn>(egl, "eglGetCurrentDisplay");
    auto swap   = sym<SwapFn>(egl, "eglSwapInterval");
    if (vsyncOff && curDpy && swap) swap(curDpy(), 0);
    return 0;
}

} // namespace

int hw_boost() {
    int mask = 0;
    // Linux'ta nice thread başınadır: PRIO_PROCESS + 0 çağıran thread'i (Render thread'i) etkiler.
    errno = 0;
    const int cur = getpriority(PRIO_PROCESS, 0);
    if (errno == 0 && setpriority(PRIO_PROCESS, 0, -5) == 0) {
        g_origNice = cur;
        g_prioSet  = true;
        mask |= kHwThreadPrio;
    }
    return mask;
}

int hw_restore() {  // zamanlayıcı adımı Linux'ta yok (timeBeginPeriod karşılığı no-op): kHwPeriod hiç dönmez
    int mask = 0;
    if (g_prioSet) {
        if (setpriority(PRIO_PROCESS, 0, g_origNice) == 0) mask |= kHwThreadPrio;  // nice'ı geri almak izinli
        g_prioSet = false;
    }
    return mask;
}

int render_probe(std::uint8_t* shared, std::size_t capacity, bool vsyncOff) {
    if (!shared || capacity <= 4) return -3;
    static const char* const kGlx[] = {"libGLX.so.0", "libGL.so.1", "libGL.so", nullptr};
    static const char* const kEgl[] = {"libEGL.so.1", "libEGL.so", nullptr};
    const int rc = probe_glx(loaded(kGlx), shared, capacity, vsyncOff);
    if (rc != -1) return rc;
    return probe_egl(loaded(kEgl), shared, capacity, vsyncOff);
}

} // namespace hybrid
