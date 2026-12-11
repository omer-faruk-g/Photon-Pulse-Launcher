// bgthrottle_test.cpp — Arka plan süreç kısıcı (Minecraft'sız, gerçek süreçlerle):
//  Test exe'si kendini iki sahte ada kopyalar ve "--dummy N" ile başlatır; sahte süreçler paylaşılan bellekteki
//  sayaçlarını sürekli artırır. Kısılan süreç çalışmaya devam etmeli, askıya alınan süreç durmalı, geri alınca
//  ikisi de eski haline dönmeli. Çökme taklidi: tablo unutulur, durum dosyasından geri alınır.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>

#include <cstdio>
#include <cwchar>

#include "bgthrottle.h"

namespace {

struct Shared {
    volatile LONG counter[3];
    volatile LONG stop;
};

const CLSID kClsidEnum  = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID   kIidEnum    = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const IID   kIidClient  = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const IID   kIidRender  = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};

// Ses çalan sahte süreç: varsayılan çıkışa WASAPI paylaşımlı akışla sessizlik yazar (oturum "etkin" görünür).
// Ses cihazı yoksa 4 ile hemen çıkar.
int dummy_audio(Shared* sh) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 4;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice*           dev = nullptr;
    IAudioClient*        ac = nullptr;
    IAudioRenderClient*  rc = nullptr;
    WAVEFORMATEX*        wf = nullptr;
    int code = 4;
    if (SUCCEEDED(CoCreateInstance(kClsidEnum, nullptr, CLSCTX_ALL, kIidEnum, reinterpret_cast<void**>(&en))) &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) &&
        SUCCEEDED(dev->Activate(kIidClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ac))) &&
        SUCCEEDED(ac->GetMixFormat(&wf)) &&
        SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, wf, nullptr)) &&  // 200 ms tampon
        SUCCEEDED(ac->GetService(kIidRender, reinterpret_cast<void**>(&rc))) && SUCCEEDED(ac->Start())) {
        code = 0;
        UINT32 cap = 0;
        ac->GetBufferSize(&cap);
        for (int i = 0; i < 30000 && !sh->stop; ++i) {
            UINT32 pad = 0;
            BYTE*  d = nullptr;
            if (SUCCEEDED(ac->GetCurrentPadding(&pad)) && cap > pad && SUCCEEDED(rc->GetBuffer(cap - pad, &d)))
                rc->ReleaseBuffer(cap - pad, AUDCLNT_BUFFERFLAGS_SILENT);
            InterlockedIncrement(&sh->counter[2]);
            Sleep(1);
        }
        ac->Stop();
    }
    if (wf) CoTaskMemFree(wf);
    if (rc) rc->Release();
    if (ac) ac->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    CoUninitialize();
    return code;
}

constexpr wchar_t kMapName[] = L"Local\\HybridBgThrottleTest";
int g_fail = 0;

void check(bool ok, const char* what) {
    std::printf("[bgthrottle_test] %-62s %s\n", what, ok ? "OK" : "HATA");
    if (!ok) ++g_fail;
}

int dummy(int idx) {
    HANDLE m = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, kMapName);
    if (!m) return 2;
    auto* sh = static_cast<Shared*>(MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (!sh) return 3;
    int code = 0;
    if (idx == 2) code = dummy_audio(sh);
    else
        for (int i = 0; i < 30000 && !sh->stop; ++i) {  // en fazla ~30 s
            InterlockedIncrement(&sh->counter[idx]);
            Sleep(1);
        }
    UnmapViewOfFile(sh);
    CloseHandle(m);
    return code;
}

// Sayaç 'ms' boyunca ilerledi mi?
bool advancing(Shared* sh, int idx, DWORD ms) {
    const LONG a = sh->counter[idx];
    Sleep(ms);
    return sh->counter[idx] != a;
}

bool eco_on(HANDLE h, bool* known) {
    PROCESS_POWER_THROTTLING_STATE s{};
    s.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    *known = GetProcessInformation(h, ProcessPowerThrottling, &s, sizeof(s)) != 0;
    return (s.ControlMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED) &&
           (s.StateMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED);
}

bool file_exists(const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc >= 3 && std::wcscmp(argv[1], L"--dummy") == 0) return dummy(argv[2][0] - L'0');

    wchar_t self[MAX_PATH], dir[MAX_PATH], eco[MAX_PATH], susp[MAX_PATH], state[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wcscpy(dir, self);
    *std::wcsrchr(dir, L'\\') = 0;
    std::swprintf(eco, MAX_PATH, L"%ls\\bg_dummy_eco.exe", dir);
    std::swprintf(susp, MAX_PATH, L"%ls\\bg_dummy_susp.exe", dir);
    std::swprintf(state, MAX_PATH, L"%ls\\bg_state_test.txt", dir);
    DeleteFileW(state);
    if (!CopyFileW(self, eco, FALSE) || !CopyFileW(self, susp, FALSE)) { std::printf("kopyalama basarisiz\n"); return 1; }

    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), kMapName);
    auto* sh = static_cast<Shared*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (!sh) { std::printf("paylasilan bellek yok\n"); return 1; }

    PROCESS_INFORMATION pi[2]{};
    const wchar_t* exe[2] = {eco, susp};
    for (int i = 0; i < 2; ++i) {
        wchar_t cmd[MAX_PATH + 32];
        std::swprintf(cmd, MAX_PATH + 32, L"\"%ls\" --dummy %d", exe[i], i);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        // NORMAL açıkça: üst süreç BELOW_NORMAL ise (örn. GitHub runner) çocuk onu miras alır ve kısma yolu sınanmaz.
        if (!CreateProcessW(exe[i], cmd, nullptr, nullptr, FALSE, NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi[i])) {
            std::printf("sahte surec baslatilamadi\n");
            return 1;
        }
    }
    Sleep(200);
    check(advancing(sh, 0, 100) && advancing(sh, 1, 100), "sahte surecler calisiyor");

    // svchost.exe yasak listede: kullanıcı yazsa da reddedilir. Büyük/küçük harf duyarsız eşleşme.
    const int accepted = hybrid::bg_configure(L" bg_dummy_eco.exe , svchost.exe,,", L"BG_DUMMY_SUSP.EXE", state);
    check(accepted == 2, "liste: 2 ad kabul, svchost.exe reddedildi");

    // Başlangıç önceliği ortama bağlı (örn. CI runner'ı NORMAL dışında başlatabilir): geri alma buna dönmeli.
    const DWORD prio0 = GetPriorityClass(pi[0].hProcess);
    std::printf("[bgthrottle_test] eco sureci baslangic onceligi: 0x%lx\n", prio0);
    int s = 0;
    int n = hybrid::bg_apply_once();
    hybrid::bg_count(&s);
    check(n == 2 && s == 1, "uygula: 2 surec kisildi, 1'i askida");
    check(GetPriorityClass(pi[0].hProcess) == BELOW_NORMAL_PRIORITY_CLASS, "eco sureci: BELOW_NORMAL oncelik");
    bool known = false;
    const bool eco1 = eco_on(pi[0].hProcess, &known);
    if (known) check(eco1, "eco sureci: EcoQoS acik (GetProcessInformation)");
    else std::printf("[bgthrottle_test] EcoQoS durumu okunamadi (bu Windows'ta GetProcessInformation desteklemiyor)\n");
    check(advancing(sh, 0, 150), "eco sureci calismaya devam ediyor");
    check(!advancing(sh, 1, 150), "askidaki surec durdu");
    check(file_exists(state), "durum dosyasi yazildi");
    check(hybrid::bg_apply_once() == 2, "tekrar tarama: kopya kayit yok");

    hybrid::bg_restore_all();
    const DWORD prio1 = GetPriorityClass(pi[0].hProcess);
    if (prio1 != prio0) std::printf("[bgthrottle_test] geri al: oncelik 0x%lx, beklenen 0x%lx\n", prio1, prio0);
    check(prio1 == prio0, "geri al: oncelik baslangictaki gibi");
    if (known) check(!eco_on(pi[0].hProcess, &known), "geri al: EcoQoS kapali");
    check(advancing(sh, 1, 150), "geri al: askidaki surec yeniden calisiyor");
    check(!file_exists(state) && hybrid::bg_count(nullptr) == 0, "geri al: tablo bos, durum dosyasi silindi");

    // Çökme taklidi: kısıtlar uygulanmış, tablo kaybolmuş; yalnızca durum dosyası kalmış.
    hybrid::bg_apply_once();
    hybrid::bg_forget();
    check(!advancing(sh, 1, 150), "cokme taklidi: surec hala askida");
    const int rec = hybrid::bg_recover();
    check(rec == 2, "kurtarma: durum dosyasindan 2 surec geri alindi");
    const DWORD prio2 = GetPriorityClass(pi[0].hProcess);
    if (prio2 != prio0) std::printf("[bgthrottle_test] kurtarma: oncelik 0x%lx, beklenen 0x%lx\n", prio2, prio0);
    check(advancing(sh, 1, 150) && prio2 == prio0, "kurtarma: surec calisiyor, oncelik baslangictaki gibi");
    check(!file_exists(state), "kurtarma: durum dosyasi silindi");

    // Ses koruması: askıya alma listesindeki süreç ses çalıyorsa (WASAPI oturumu etkin) askıya alınmaz.
    {
        wchar_t aud[MAX_PATH], cmd[MAX_PATH + 32];
        std::swprintf(aud, MAX_PATH, L"%ls\\bg_dummy_audio.exe", dir);
        std::swprintf(cmd, MAX_PATH + 32, L"\"%ls\" --dummy 2", aud);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pa{};
        if (CopyFileW(self, aud, FALSE) && CreateProcessW(aud, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pa)) {
            // Sabit bekleme yetmiyordu (yeni exe ilk açılışta AV taramasıyla gecikebilir): sayaç ancak WASAPI akışı
            // başladıktan sonra artar; en fazla 10 s beklenir, süreç çıkarsa ses cihazı yok demektir.
            DWORD code = STILL_ACTIVE;
            for (int w = 0; w < 200 && sh->counter[2] == 0; ++w) {
                if (WaitForSingleObject(pa.hProcess, 50) == WAIT_OBJECT_0) break;
            }
            GetExitCodeProcess(pa.hProcess, &code);
            Sleep(200);  // oturum durumu Start'tan hemen sonra "etkin"e geçmeyebilir
            if (code != STILL_ACTIVE) {
                std::printf("[bgthrottle_test] ses cihazi yok (cikis %lu): ses korumasi testi atlandi\n", code);
            } else {
                hybrid::bg_configure(L"", L"bg_dummy_audio.exe", state);
                int sa = -1;
                hybrid::bg_apply_once();
                hybrid::bg_count(&sa);
                check(sa == 0, "ses korumasi: ses calan surec askiya listesine girmedi");
                check(advancing(sh, 2, 150), "ses korumasi: ses calan surec calismaya devam ediyor");
                hybrid::bg_restore_all();
                hybrid::bg_configure(L"bg_dummy_eco.exe", L"bg_dummy_susp.exe", state);
            }
            TerminateProcess(pa.hProcess, 0);
            WaitForSingleObject(pa.hProcess, 5000);
            CloseHandle(pa.hThread);
            CloseHandle(pa.hProcess);
        } else {
            check(false, "ses korumasi: sahte ses sureci baslatilamadi");
        }
        DeleteFileW(aud);
    }

    // Thread: test konsolu ön planda değil (ya da değilse) uygulanmaz; start/stop güvenli ve tekrar çağrılabilir.
    alignas(4) std::uint8_t counters[8]{};
    check(hybrid::bg_start(counters) == 0 && hybrid::bg_start(counters) == -1, "thread: baslar, ikinci baslatma reddedilir");
    Sleep(600);
    hybrid::bg_stop();
    hybrid::bg_stop();
    check(advancing(sh, 1, 150) && hybrid::bg_count(nullptr) == 0, "thread: durdurunca her sey geri alinmis");

    sh->stop = 1;
    for (auto& p : pi) {
        WaitForSingleObject(p.hProcess, 5000);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
    }
    UnmapViewOfFile(sh);
    CloseHandle(map);
    DeleteFileW(eco);
    DeleteFileW(susp);
    std::printf("[bgthrottle_test] %s\n", g_fail ? "BASARISIZ" : "BASARILI");
    return g_fail ? 1 : 0;
}
