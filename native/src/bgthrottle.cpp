// bgthrottle.cpp — Arka plan süreç kısıcı (bkz. bgthrottle.h).
// Tüm durum statik sabit dizilerde; heap kullanılmaz. Tablo yalnızca worker thread'i (ya da thread yokken
// çağıran tek thread) tarafından değiştirilir; DllMain acil geri alma kilitsizdir (o anda diğer thread'ler ölüdür).
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "bgthrottle.h"

#include <windows.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>

namespace hybrid {
namespace {

using NtProcFn = LONG(NTAPI*)(HANDLE);

constexpr int          kNameLen = 64;
constexpr std::uint8_t kFlagEco = 1, kFlagPrio = 2, kFlagSusp = 4;
constexpr DWORD        kPollMs = 250;   // ön plan yoklaması: Alt-Tab'dan sonra en geç 250 ms'de geri alınır
constexpr DWORD        kRescanMs = 2000; // ön plandayken yeni açılan süreçler (Chrome sekmeleri) için tarama

struct Entry {
    DWORD        pid;
    FILETIME     created;   // PID yeniden kullanımına karşı: geri alırken eşleşmeli
    DWORD        origPrio;
    ULONG        origCtl;   // özgün güç kısıtlaması (okunamazsa 0/0 = sistem yönetir)
    ULONG        origState;
    std::uint8_t flags;
};

// Kullanıcı listesinde olsa bile asla dokunulmayan süreçler (Windows çekirdek/kabuk/güvenlik + JVM'ler).
const wchar_t* const kDeny[] = {
    L"system", L"registry", L"memory compression", L"smss.exe", L"csrss.exe", L"wininit.exe", L"winlogon.exe",
    L"services.exe", L"lsass.exe", L"lsaiso.exe", L"svchost.exe", L"dwm.exe", L"explorer.exe", L"fontdrvhost.exe",
    L"audiodg.exe", L"sihost.exe", L"ctfmon.exe", L"taskhostw.exe", L"runtimebroker.exe", L"searchhost.exe",
    L"startmenuexperiencehost.exe", L"shellexperiencehost.exe", L"textinputhost.exe", L"msmpeng.exe", L"nissrv.exe",
    L"securityhealthservice.exe", L"conhost.exe", L"taskmgr.exe", L"java.exe", L"javaw.exe",
    L"hybridlauncher.exe"};

wchar_t g_eco[kBgMaxNames][kNameLen];
wchar_t g_susp[kBgMaxNames][kNameLen];
int     g_ecoN = 0, g_suspN = 0;
wchar_t g_statePath[MAX_PATH];
wchar_t g_winDir[MAX_PATH];
UINT    g_winDirLen = 0;

Entry         g_tab[kBgMaxEntries];
int           g_n = 0;
std::uint8_t* g_counters = nullptr;
HANDLE        g_thread = nullptr;
HANDLE        g_stopEvt = nullptr;
volatile LONG g_running = 0;
char          g_io[kBgMaxEntries * 96];  // durum dosyası okuma/yazma tamponu (statik)
NtProcFn      g_ntSuspend = nullptr;     // bg_configure çözer (DllMain'de statik başlatma olmasın)
NtProcFn      g_ntResume  = nullptr;

NtProcFn nt_fn(const char* name) {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt ? reinterpret_cast<NtProcFn>(reinterpret_cast<void*>(GetProcAddress(nt, name))) : nullptr;
}

bool denied(const wchar_t* n) {
    for (const wchar_t* d : kDeny)
        if (_wcsicmp(n, d) == 0) return true;
    return false;
}

// "a.exe, B.exe" -> küçük harf, kırpılmış adlar. Yasak/uzun/boş adlar atlanır.
int parse_list(const wchar_t* s, wchar_t (*out)[kNameLen], int& n) {
    n = 0;
    if (!s) return 0;
    while (*s) {
        while (*s == L',' || std::iswspace(*s)) ++s;
        const wchar_t* b = s;
        while (*s && *s != L',') ++s;
        const wchar_t* e = s;
        while (e > b && std::iswspace(e[-1])) --e;
        const std::size_t len = static_cast<std::size_t>(e - b);
        if (len == 0 || len >= kNameLen || n >= kBgMaxNames) continue;
        for (std::size_t i = 0; i < len; ++i) out[n][i] = static_cast<wchar_t>(std::towlower(b[i]));
        out[n][len] = 0;
        if (!denied(out[n])) ++n;
    }
    return n;
}

bool in_list(const wchar_t* name, const wchar_t (*list)[kNameLen], int n) {
    for (int i = 0; i < n; ++i)
        if (_wcsicmp(name, list[i]) == 0) return true;
    return false;
}

// ---- Ses çalan süreçler (WASAPI): askıya alınmaz (müzik, video, sesli sohbet) ----
constexpr int kAudioMax = 32;
wchar_t g_audio[kAudioMax][kNameLen];
int     g_audioN = 0;

const GUID kClsidMMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const GUID kIidIMMDeviceEnumerator  = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const GUID kIidIAudioSessionMgr2    = {0x77AA99A0, 0x1BD6, 0x484F, {0x8B, 0xC7, 0x2C, 0x65, 0x4C, 0x9A, 0x9B, 0x6F}};
const GUID kIidIAudioSessionCtl2    = {0xBFB7FF88, 0x7239, 0x4FC9, {0x8F, 0xA2, 0x07, 0xC9, 0x50, 0xBE, 0x9C, 0x6D}};

void add_audio_pid(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return;
    wchar_t path[MAX_PATH];
    DWORD len = MAX_PATH;
    if (QueryFullProcessImageNameW(h, 0, path, &len)) {
        const wchar_t* base = path;
        for (const wchar_t* q = path; *q; ++q)
            if (*q == L'\\' || *q == L'/') base = q + 1;
        if (std::wcslen(base) < kNameLen && !in_list(base, g_audio, g_audioN)) {
            std::wcscpy(g_audio[g_audioN], base);
            ++g_audioN;
        }
    }
    CloseHandle(h);
}

// Varsayılan çıkış aygıtında etkin ses oturumu olan süreçlerin exe adları. Aynı exe'nin tüm süreçleri korunur
// (tarayıcıda ses ayrı süreçten çalar). COM hatasında liste boş kalır: davranış eskisi gibi.
void scan_audio() {
    g_audioN = 0;
    const HRESULT ci = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator*     en  = nullptr;
    IMMDevice*               dev = nullptr;
    IAudioSessionManager2*   mgr = nullptr;
    IAudioSessionEnumerator* se  = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIidIMMDeviceEnumerator,
                                   reinterpret_cast<void**>(&en))) &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) &&
        SUCCEEDED(dev->Activate(kIidIAudioSessionMgr2, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr))) &&
        SUCCEEDED(mgr->GetSessionEnumerator(&se))) {
        int n = 0;
        se->GetCount(&n);
        for (int i = 0; i < n && g_audioN < kAudioMax; ++i) {
            IAudioSessionControl* c = nullptr;
            if (FAILED(se->GetSession(i, &c)) || !c) continue;
            AudioSessionState st = AudioSessionStateInactive;
            IAudioSessionControl2* c2 = nullptr;
            DWORD pid = 0;
            if (SUCCEEDED(c->GetState(&st)) && st == AudioSessionStateActive &&
                SUCCEEDED(c->QueryInterface(kIidIAudioSessionCtl2, reinterpret_cast<void**>(&c2))) &&
                SUCCEEDED(c2->GetProcessId(&pid)) && pid > 4)
                add_audio_pid(pid);
            if (c2) c2->Release();
            c->Release();
        }
    }
    if (se) se->Release();
    if (mgr) mgr->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    if (ci == S_OK || ci == S_FALSE) CoUninitialize();
}

bool same_time(const FILETIME& a, const FILETIME& b) {
    return a.dwLowDateTime == b.dwLowDateTime && a.dwHighDateTime == b.dwHighDateTime;
}

bool created_of(HANDLE h, FILETIME* c) {
    FILETIME e, k, u;
    return GetProcessTimes(h, c, &e, &k, &u) != 0;
}

// Windows klasörü altındaki (System32 vb.) exe'ler reddedilir; yol okunamazsa da reddedilir.
bool system_path(HANDLE h) {
    wchar_t path[MAX_PATH * 2];
    DWORD len = MAX_PATH * 2;
    if (!QueryFullProcessImageNameW(h, 0, path, &len)) return true;
    return g_winDirLen > 0 && len > g_winDirLen && _wcsnicmp(path, g_winDir, g_winDirLen) == 0 &&
           path[g_winDirLen] == L'\\';
}

void publish_counts() {
    if (!g_counters) return;
    int s = 0;
    for (int i = 0; i < g_n; ++i) s += (g_tab[i].flags & kFlagSusp) ? 1 : 0;
    __atomic_store_n(reinterpret_cast<std::int32_t*>(g_counters), g_n, __ATOMIC_RELAXED);
    __atomic_store_n(reinterpret_cast<std::int32_t*>(g_counters + 4), s, __ATOMIC_RELAXED);
}

// Tablo değişince yazılır; boşsa dosya silinir. Biçim: satır başına "pid lo hi prio ctl state flags".
void save_state() {
    if (!g_statePath[0]) return;
    if (g_n == 0) {
        DeleteFileW(g_statePath);
        return;
    }
    int len = 0;
    for (int i = 0; i < g_n; ++i) {
        const Entry& e = g_tab[i];
        len += std::snprintf(g_io + len, sizeof(g_io) - len, "%lu %lu %lu %lu %lu %lu %u\n", e.pid,
                             e.created.dwLowDateTime, e.created.dwHighDateTime, e.origPrio, e.origCtl, e.origState,
                             static_cast<unsigned>(e.flags));
    }
    HANDLE f = CreateFileW(g_statePath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD w = 0;
    WriteFile(f, g_io, static_cast<DWORD>(len), &w, nullptr);
    CloseHandle(f);
}

void throttle(HANDLE h, Entry& e, bool suspend) {
    PROCESS_POWER_THROTTLING_STATE cur{};
    cur.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    if (GetProcessInformation(h, ProcessPowerThrottling, &cur, sizeof(cur))) {
        e.origCtl   = cur.ControlMask;
        e.origState = cur.StateMask;
    }
    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pt.StateMask   = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;  // EcoQoS açık
    if (SetProcessInformation(h, ProcessPowerThrottling, &pt, sizeof(pt))) e.flags |= kFlagEco;

    e.origPrio = GetPriorityClass(h);
    if ((e.origPrio == NORMAL_PRIORITY_CLASS || e.origPrio == ABOVE_NORMAL_PRIORITY_CLASS) &&
        SetPriorityClass(h, BELOW_NORMAL_PRIORITY_CLASS))
        e.flags |= kFlagPrio;

    if (suspend) {
        if (g_ntSuspend && g_ntSuspend(h) >= 0) e.flags |= kFlagSusp;
    }
}

// Geri alır. Süreç kapanmışsa ya da PID başka sürece geçmişse (oluşturma zamanı farklı) dokunmaz.
bool restore_entry(const Entry& e) {
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION,
                           FALSE, e.pid);
    if (!h) return false;
    FILETIME c;
    if (!created_of(h, &c) || !same_time(c, e.created)) {
        CloseHandle(h);
        return false;
    }
    if (e.flags & kFlagSusp) {
        if (g_ntResume) g_ntResume(h);
    }
    if (e.flags & kFlagEco) {
        PROCESS_POWER_THROTTLING_STATE pt{};
        pt.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pt.ControlMask = e.origCtl;    // 0/0: kısıtlama kararı yeniden sisteme (ya da uygulamaya) bırakılır
        pt.StateMask   = e.origState;
        SetProcessInformation(h, ProcessPowerThrottling, &pt, sizeof(pt));
    }
    // Kullanıcı o arada önceliği elle değiştirdiyse ezme.
    if ((e.flags & kFlagPrio) && GetPriorityClass(h) == BELOW_NORMAL_PRIORITY_CLASS) SetPriorityClass(h, e.origPrio);
    CloseHandle(h);
    return true;
}

// Kapanmış süreçlerin kayıtlarını atar (HUD sayısı doğru kalsın, tablo dolmasın).
bool prune_dead() {
    bool changed = false;
    for (int i = 0; i < g_n;) {
        HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, g_tab[i].pid);
        FILETIME c;
        const bool alive = h && WaitForSingleObject(h, 0) == WAIT_TIMEOUT && created_of(h, &c) &&
                           same_time(c, g_tab[i].created);
        if (h) CloseHandle(h);
        if (alive) {
            ++i;
        } else {
            g_tab[i] = g_tab[--g_n];
            changed = true;
        }
    }
    return changed;
}

bool known(DWORD pid, const FILETIME& c) {
    for (int i = 0; i < g_n; ++i)
        if (g_tab[i].pid == pid && same_time(g_tab[i].created, c)) return true;
    return false;
}

bool foreground_is_ours() {
    HWND w = GetForegroundWindow();
    if (!w) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

DWORD WINAPI worker(LPVOID) {
    bool  applied = false;
    DWORD lastScan = 0;
    while (WaitForSingleObject(g_stopEvt, kPollMs) == WAIT_TIMEOUT) {
        if (foreground_is_ours()) {
            const DWORD now = GetTickCount();
            if (!applied || now - lastScan >= kRescanMs) {
                bg_apply_once();
                lastScan = now;
                applied  = true;
            }
        } else if (applied) {
            bg_restore_all();
            applied = false;
        }
    }
    return 0;
}

} // namespace

int bg_configure(const bg_char* eco, const bg_char* suspend, const bg_char* statePath) {
    parse_list(eco, g_eco, g_ecoN);
    parse_list(suspend, g_susp, g_suspN);
    g_statePath[0] = 0;
    if (statePath && std::wcslen(statePath) < MAX_PATH) std::wcscpy(g_statePath, statePath);
    g_ntSuspend = nt_fn("NtSuspendProcess");
    g_ntResume  = nt_fn("NtResumeProcess");
    g_winDirLen = GetWindowsDirectoryW(g_winDir, MAX_PATH);
    if (g_winDirLen >= MAX_PATH) g_winDirLen = 0;
    return g_ecoN + g_suspN;
}

int bg_apply_once() {
    bool changed = prune_dead();
    if (g_suspN > 0) scan_audio();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        const DWORD self = GetCurrentProcessId();
        DWORD mySession = 0;
        ProcessIdToSessionId(self, &mySession);
        PROCESSENTRY32W pe;
        pe.dwSize = sizeof(pe);
        for (BOOL ok = Process32FirstW(snap, &pe); ok && g_n < kBgMaxEntries; ok = Process32NextW(snap, &pe)) {
            const DWORD pid = pe.th32ProcessID;
            if (pid <= 4 || pid == self || denied(pe.szExeFile)) continue;
            bool susp = in_list(pe.szExeFile, g_susp, g_suspN);
            if (susp && in_list(pe.szExeFile, g_audio, g_audioN)) susp = false;  // ses çalıyor: askıya alma
            if (!susp && !in_list(pe.szExeFile, g_eco, g_ecoN)) continue;
            DWORD session = 0;
            if (!ProcessIdToSessionId(pid, &session) || session != mySession) continue;

            HANDLE h = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION |
                                       (susp ? PROCESS_SUSPEND_RESUME : 0),
                                   FALSE, pid);
            if (!h) continue;  // korumalı / yükseltilmiş süreç: dokunulamaz, atla
            Entry e{};
            e.pid = pid;
            if (created_of(h, &e.created) && !known(pid, e.created) && !system_path(h)) {
                throttle(h, e, susp);
                if (e.flags) {
                    g_tab[g_n++] = e;
                    changed = true;
                }
            }
            CloseHandle(h);
        }
        CloseHandle(snap);
    }
    if (changed) {
        save_state();
        publish_counts();
    }
    return g_n;
}

void bg_restore_all() {
    for (int i = 0; i < g_n; ++i) restore_entry(g_tab[i]);
    g_n = 0;
    save_state();
    publish_counts();
}

void bg_forget() {
    g_n = 0;
    publish_counts();
}

int bg_recover() {
    if (!g_statePath[0]) return 0;
    HANDLE f = CreateFileW(g_statePath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD len = 0;
    ReadFile(f, g_io, sizeof(g_io) - 1, &len, nullptr);
    CloseHandle(f);
    g_io[len] = 0;

    int restored = 0;
    char* p = g_io;
    while (*p) {
        Entry e{};
        unsigned long v[7];
        int k = 0;
        for (; k < 7; ++k) {
            char* end = nullptr;
            v[k] = std::strtoul(p, &end, 10);
            if (end == p) break;
            p = end;
        }
        while (*p && *p != '\n') ++p;
        if (*p) ++p;
        if (k != 7) continue;
        e.pid                    = v[0];
        e.created.dwLowDateTime  = v[1];
        e.created.dwHighDateTime = v[2];
        e.origPrio               = v[3];
        e.origCtl                = v[4];
        e.origState              = v[5];
        e.flags                  = static_cast<std::uint8_t>(v[6]);
        if (restore_entry(e)) ++restored;
    }
    DeleteFileW(g_statePath);
    return restored;
}

int bg_count(int* suspended) {
    if (suspended) {
        int s = 0;
        for (int i = 0; i < g_n; ++i) s += (g_tab[i].flags & kFlagSusp) ? 1 : 0;
        *suspended = s;
    }
    return g_n;
}

int bg_start(std::uint8_t* counters) {
    if (InterlockedCompareExchange(&g_running, 1, 0) != 0) return -1;
    g_counters = counters;
    g_stopEvt  = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_thread   = g_stopEvt ? CreateThread(nullptr, 0, worker, nullptr, 0, nullptr) : nullptr;
    if (!g_thread) {
        if (g_stopEvt) CloseHandle(g_stopEvt);
        g_stopEvt = nullptr;
        InterlockedExchange(&g_running, 0);
        return -2;
    }
    return 0;
}

void bg_stop() {
    if (InterlockedCompareExchange(&g_running, 0, 1) != 1) return;
    SetEvent(g_stopEvt);
    WaitForSingleObject(g_thread, 5000);
    CloseHandle(g_thread);
    CloseHandle(g_stopEvt);
    g_thread  = nullptr;
    g_stopEvt = nullptr;
    bg_restore_all();
    g_counters = nullptr;
}

void bg_emergency_restore() {
    if (InterlockedCompareExchange(&g_running, 0, 1) != 1) return;
    for (int i = 0; i < g_n; ++i) restore_entry(g_tab[i]);
    g_n = 0;
    if (g_statePath[0]) DeleteFileW(g_statePath);
}

} // namespace hybrid
