// bgwatch.cpp — Oyun Modu çökme bekçisi (bkz. bgwatch.h). Geri alma, oyunun çıkardığı engine.dll'in
// hybrid_bg_recover export'u ile yapılır (launcher exe'de askıya alma kodu yok: antivirüs exe'yi kilitliyordu).
// PID + oluşturma zamanı eşleşmezse (PID yeniden kullanılmışsa) sürece dokunulmaz.
#include "bgwatch.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>

#include <cwchar>
#endif

namespace hl {

#ifdef _WIN32

// engine.dll durum dosyasının yanında (<gameDir>/hybridengine). Durum dosyası yoksa DLL hiç yüklenmez.
int bg_recover_now(const fs::path& statePath) {
    std::error_code ec;
    if (!fs::exists(statePath, ec)) return 0;
    HMODULE dll = LoadLibraryExW((statePath.parent_path() / "engine.dll").wstring().c_str(), nullptr,
                                 LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) return -1;
    using RecoverFn = int (*)(const wchar_t*);
    const auto fn = reinterpret_cast<RecoverFn>(reinterpret_cast<void*>(GetProcAddress(dll, "hybrid_bg_recover")));
    const int n = fn ? fn(statePath.wstring().c_str()) : -1;
    FreeLibrary(dll);
    return n;
}

long bg_watch_spawn(long gamePid, const fs::path& statePath, std::string& err) {
    wchar_t self[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) {
        err = "launcher yolu okunamadi";
        return 0;
    }
    const std::vector<std::string> argv = {U(fs::path(std::wstring(self, n))), "--watch", std::to_string(gamePid),
                                           U(statePath)};
    return spawn_detached(argv, exe_dir(), exe_dir() / "bgwatch.log", err);
}

int bg_watch_main() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);  // char** argv ANSI: Türkçe yollar bozulmasın
    if (!argv) return 2;
    int rc = 2;
    for (int i = 1; i + 2 < argc; ++i) {
        if (std::wcscmp(argv[i], L"--watch") != 0) continue;
        const DWORD pid = std::wcstoul(argv[i + 1], nullptr, 10);
        HANDLE h = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr;
        if (h) {
            WaitForSingleObject(h, INFINITE);  // oyun hangi yolla biterse bitsin (normal, çökme, sonlandırma)
            CloseHandle(h);
        }
        // Normal çıkışta DllMain zaten geri almış ve dosyayı silmiştir: bg_recover 0 döner.
        bg_recover_now(fs::path(argv[i + 2]));
        rc = 0;
        break;
    }
    LocalFree(argv);
    return rc;
}

#else

// Linux'ta bekçi yok: bgthrottle_linux durum dosyasını oyunun sonraki açılışında kurtarır.
int bg_recover_now(const fs::path&) { return 0; }
long bg_watch_spawn(long, const fs::path&, std::string& err) {
    err = "bekci yalnizca Windows'ta";
    return 0;
}
int bg_watch_main() { return 2; }

#endif

} // namespace hl
