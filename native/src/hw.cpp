// hw.cpp — süreç/thread önceliği, çekirdek ipucu, güç kısıtlaması, zamanlayıcı, swap interval.
// Not: NvOptimusEnablement gibi dışa aktarımlar sürücü tarafından yalnızca EXE'den okunur; DLL'de etkisizdir.
// Harici GPU seçimi Windows'un UserGpuPreferences anahtarıyla (javaw.exe -> GpuPreference=2) yapılır.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "hw.h"

#include <windows.h>
#include <timeapi.h>  // timeBeginPeriod / timeEndPeriod (winmm)

#include <cstring>

namespace hybrid {
namespace {

using NtSetTimerResolutionFn = LONG(NTAPI*)(ULONG desired, BOOLEAN set, PULONG current);
bool  g_timerSet  = false;
bool  g_periodSet = false;  // timeBeginPeriod(1) eşleşmemiş istek var
bool  g_prioSet   = false;
DWORD g_origPrio  = NORMAL_PRIORITY_CLASS;  // launcher ABOVE_NORMAL ile başlatır; çıkışta ona dönülür

NtSetTimerResolutionFn nt_timer() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt ? reinterpret_cast<NtSetTimerResolutionFn>(
                    reinterpret_cast<void*>(GetProcAddress(nt, "NtSetTimerResolution")))
              : nullptr;
}

// En hızlı mantıksal işlemciyi seçer: en yüksek EfficiencyClass (P-core), sonra en yüksek SchedulingClass
// (Windows'un "favori çekirdek" sırası). Eşitlikte çekirdek 0 dışını tercih eder (kesmeler orada yoğun).
bool pick_fast_core(PROCESSOR_NUMBER* out) {
    alignas(8) unsigned char buf[16384];  // 12 mantıksal işlemci için ~400 B yeter; yığında, heap yok
    ULONG len = 0;
    if (!GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf), sizeof(buf), &len,
                                    GetCurrentProcess(), 0))
        return false;
    int bestScore = -1;
    for (ULONG off = 0; off < len;) {
        auto* e = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf + off);
        if (e->Size == 0) break;
        if (e->Type == CpuSetInformation && !e->CpuSet.Parked && !e->CpuSet.Allocated) {
            const int score = (e->CpuSet.EfficiencyClass << 16) | (e->CpuSet.SchedulingClass << 8) |
                              (e->CpuSet.CoreIndex != 0 ? 1 : 0);
            if (score > bestScore) {
                bestScore    = score;
                out->Group   = e->CpuSet.Group;
                out->Number  = e->CpuSet.LogicalProcessorIndex;
                out->Reserved = 0;
            }
        }
        off += e->Size;
    }
    return bestScore >= 0;
}

void write_text(std::uint8_t* shared, std::size_t capacity, const char* s) {
    std::size_t n = s ? std::strlen(s) : 0;
    if (n > capacity - 4) n = capacity - 4;  // taşmayı kes
    std::memcpy(shared + 4, s, n);
    const std::int32_t len = static_cast<std::int32_t>(n);
    std::memcpy(shared, &len, sizeof(len));
}

} // namespace

int hw_boost() {
    int mask = 0;
    const DWORD orig = GetPriorityClass(GetCurrentProcess());
    if (!g_prioSet && SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS)) {
        mask |= kHwPriorityClass;
        g_origPrio = orig ? orig : NORMAL_PRIORITY_CLASS;
        g_prioSet  = true;
    }
    if (SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST)) mask |= kHwThreadPrio;

    PROCESSOR_NUMBER pn;
    if (pick_fast_core(&pn) && SetThreadIdealProcessorEx(GetCurrentThread(), &pn, nullptr)) mask |= kHwIdealCore;

    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pt.StateMask   = 0;  // kontrol edilir + kapalı = asla kısma
    if (SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof(pt))) mask |= kHwNoThrottle;

    if (auto fn = nt_timer()) {
        ULONG cur = 0;
        if (fn(5000, TRUE, &cur) >= 0) {  // 100 ns birimi: 5000 = 0.5 ms (donanım en az 0.5 ms verir)
            mask |= kHwTimer;
            g_timerSet = true;
        }
    }
    // Windows süreç başına en ince isteği uygular: Nt 0.5 ms başarılıysa etkin çözünürlük 0.5 ms kalır.
    if (!g_periodSet && timeBeginPeriod(1) == TIMERR_NOERROR) {
        mask |= kHwPeriod;
        g_periodSet = true;
    }
    return mask;
}

int hw_restore() {
    int mask = 0;
    if (g_periodSet) {
        if (timeEndPeriod(1) == TIMERR_NOERROR) mask |= kHwPeriod;
        g_periodSet = false;
    }
    if (g_timerSet) {
        if (auto fn = nt_timer()) {
            ULONG cur = 0;
            if (fn(5000, FALSE, &cur) >= 0) mask |= kHwTimer;
        }
        g_timerSet = false;
    }
    if (g_prioSet) {
        if (SetPriorityClass(GetCurrentProcess(), g_origPrio)) mask |= kHwPriorityClass;
        g_prioSet = false;
    }
    return mask;
}

int render_probe(std::uint8_t* shared, std::size_t capacity, bool vsyncOff) {
    if (!shared || capacity <= 4) return -3;
    HMODULE gl = GetModuleHandleW(L"opengl32.dll");  // GLFW zaten yükledi; yeni bağımlılık yok
    if (!gl) return -1;
    using CurCtxFn  = HGLRC(WINAPI*)();
    using GetProcFn = PROC(WINAPI*)(LPCSTR);
    using GetStrFn  = const unsigned char*(WINAPI*)(unsigned int);
    using GetSwapFn = int(WINAPI*)();
    using SetSwapFn = BOOL(WINAPI*)(int);
    auto curCtx  = reinterpret_cast<CurCtxFn>(reinterpret_cast<void*>(GetProcAddress(gl, "wglGetCurrentContext")));
    auto getProc = reinterpret_cast<GetProcFn>(reinterpret_cast<void*>(GetProcAddress(gl, "wglGetProcAddress")));
    auto getStr  = reinterpret_cast<GetStrFn>(reinterpret_cast<void*>(GetProcAddress(gl, "glGetString")));
    if (!curCtx || !getProc || !curCtx()) return -1;
    if (!getStr) return -2;

    constexpr unsigned int kGlRenderer = 0x1F01;
    const unsigned char* r = getStr(kGlRenderer);
    write_text(shared, capacity, r ? reinterpret_cast<const char*>(r) : "?");

    auto getSwap = reinterpret_cast<GetSwapFn>(reinterpret_cast<void*>(getProc("wglGetSwapIntervalEXT")));
    auto setSwap = reinterpret_cast<SetSwapFn>(reinterpret_cast<void*>(getProc("wglSwapIntervalEXT")));
    if (!getSwap) return 0;  // uzantı yok: sürücü interval'i yönetiyor, raporlanacak bir şey yok
    int interval = getSwap();
    if (vsyncOff && interval != 0 && setSwap && setSwap(0)) interval = getSwap();
    return interval;
}

} // namespace hybrid
