// platform.cpp — bkz. platform.h
#include "platform.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <unistd.h>
extern char** environ;
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

namespace hl {

#ifdef _WIN32
static std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
fs::path P(const std::string& utf8) { return fs::path(widen(utf8)); }
std::string U(const fs::path& p) {
    const std::wstring w = p.wstring();
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
static FILE* open_file(const fs::path& p, const wchar_t* mode) { return _wfopen(p.wstring().c_str(), mode); }
#else
fs::path P(const std::string& utf8) { return fs::path(utf8); }
std::string U(const fs::path& p) { return p.string(); }
static FILE* open_file(const fs::path& p, const wchar_t* mode) {
    return std::fopen(p.c_str(), mode[0] == L'r' ? "rb" : mode[0] == L'a' ? "ab" : "wb");
}
#endif

bool read_text(const fs::path& p, std::string& out) {
    FILE* f = open_file(p, L"rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) out.append(buf, n);
    std::fclose(f);
    return true;
}

bool write_text(const fs::path& p, const std::string& data) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    FILE* f = open_file(tmp, L"wb");
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (std::fclose(f) != 0 || !ok) return false;
    // Windows: oyun dosyayı o an okuyorsa rename paylaşım ihlaliyle düşer; kısa aralıklarla yeniden dene.
    for (int i = 0; i < 10; ++i) {
        fs::rename(tmp, p, ec);
        if (!ec) return true;
#ifdef _WIN32
        Sleep(25);
#else
        usleep(25000);
#endif
    }
    fs::remove(tmp, ec);  // başarısızsa geride .tmp bırakma
    return false;
}

bool is_windows() {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

HostOs host_os() {
#if defined(_WIN32)
    return HostOs::Windows;
#elif defined(__APPLE__)
    return HostOs::MacOS;
#else
    return HostOs::Linux;
#endif
}

bool is_macos() { return host_os() == HostOs::MacOS; }

std::string host_arch_for(bool builtArm64, bool builtX64, int procTranslated) {
    if (builtArm64) return "arm64";
    if (builtX64) return procTranslated == 1 ? "arm64" : "x86_64";
    return "other";
}

static int proc_translated() {
#ifdef __APPLE__
    int v = 0;
    std::size_t n = sizeof(v);
    if (sysctlbyname("sysctl.proc_translated", &v, &n, nullptr, 0) != 0) return 0;  // Intel Mac'te anahtar yok
    return v;
#else
    return 0;
#endif
}

std::string host_arch() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return host_arch_for(true, false, 0);
#elif defined(__x86_64__) || defined(_M_X64)
    return host_arch_for(false, true, proc_translated());
#else
    return host_arch_for(false, false, 0);
#endif
}

bool running_under_rosetta() { return proc_translated() == 1; }

std::string opener_command() {
#if defined(_WIN32)
    return {};
#elif defined(__APPLE__)
    return access("/usr/bin/open", X_OK) == 0 ? std::string("/usr/bin/open") : find_in_path("open");
#else
    return find_in_path("xdg-open");
#endif
}

std::string find_in_path(const std::string& name) {
#ifdef _WIN32
    (void)name;
    return {};
#else
    const char* path = std::getenv("PATH");
    if (!path || name.empty()) return {};
    const std::string all = path;
    for (std::size_t b = 0; b <= all.size();) {
        std::size_t e = all.find(':', b);
        if (e == std::string::npos) e = all.size();
        if (e > b) {
            const std::string cand = all.substr(b, e - b) + "/" + name;
            if (access(cand.c_str(), X_OK) == 0) return cand;
        }
        b = e + 1;
    }
    return {};
#endif
}

bool set_thread_nice(int value, int& old, std::string& err) {
#if defined(_WIN32) || defined(__APPLE__)  // macOS'ta PRIO_PROCESS 0 tüm launcher sürecini etkiler: kullanılmaz
    (void)value;
    (void)old;
    err = "yalnizca Linux";
    return false;
#else
    errno = 0;
    old = getpriority(PRIO_PROCESS, 0);  // Linux'ta 0 = çağıran thread
    if (errno != 0 || setpriority(PRIO_PROCESS, 0, value) != 0) {
        err = std::strerror(errno);
        return false;
    }
    return true;
#endif
}

#ifdef __APPLE__
// _NSGetExecutablePath sembolik bağ içerebilir; realpath ile gerçek yol (.app/Contents/MacOS/HybridLauncher).
static fs::path mac_exe_path() {
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size + 1, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    char real[PATH_MAX];
    if (realpath(buf.c_str(), real)) return fs::path(real);
    return fs::path(buf.c_str());
}
#endif

fs::path exe_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return fs::path(std::wstring(buf, n)).parent_path();
#elif defined(__APPLE__)
    const fs::path p = mac_exe_path();
    return p.empty() ? fs::current_path() : p.parent_path();
#else
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    return n > 0 ? fs::path(std::string(buf, n)).parent_path() : fs::current_path();
#endif
}

const char* const kGeneratedFiles[] = {"gfx-probe.json", "gfx-probe.log", "launcher.log", "game_output.log",
    "bgwatch.log", "xdg-open.log", "launcher_dryrun.txt", "launcher_install.txt", "launcher_mods.txt",
    "launcher_i18n.txt", "launcher_pack.txt", nullptr};

static std::string env_utf8(const char* name) {
#ifdef _WIN32
    const std::wstring w(name, name + std::strlen(name));
    const wchar_t* v = _wgetenv(w.c_str());
    return v ? U(fs::path(v)) : std::string();
#else
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
#endif
}

fs::path data_dir_for(const fs::path& exeDir, bool windows, std::string (*env)(const char*)) {
    return data_dir_for(exeDir, windows ? HostOs::Windows : HostOs::Linux, env);
}

fs::path data_dir_for(const fs::path& exeDir, HostOs os, std::string (*env)(const char*)) {
    const std::string over = env("PPL_DATA_DIR");
    if (!over.empty()) return P(over);
    std::error_code ec;
    if (fs::exists(exeDir / "portable.txt", ec)) return exeDir / "ppl-veri";
    if (os == HostOs::MacOS) {
        const std::string home = env("HOME");
        if (!home.empty() && P(home).is_absolute())
            return P(home) / "Library" / "Application Support" / "PhotonPulse" / "Launcher";
        return exeDir;
    }
    if (os == HostOs::Windows) {
        const std::string la = env("LOCALAPPDATA");
        if (!la.empty()) return P(la) / "PhotonPulse" / "Launcher";
        const std::string ad = env("APPDATA");
        if (!ad.empty()) return P(ad) / "PhotonPulse" / "Launcher";
        return exeDir;
    }
    const std::string xdg = env("XDG_STATE_HOME");
    if (!xdg.empty() && P(xdg).is_absolute()) return P(xdg) / "photonpulse-launcher";
    const std::string home = env("HOME");
    if (!home.empty()) return P(home) / ".local" / "state" / "photonpulse-launcher";
    return exeDir;
}

fs::path default_mc_dir_for(HostOs os, std::string (*env)(const char*)) {
    if (os == HostOs::Windows) {
        const std::string ad = env("APPDATA");
        return ad.empty() ? fs::path() : P(ad) / ".minecraft";
    }
    const std::string home = env("HOME");
    if (home.empty()) return {};
    if (os == HostOs::MacOS) return P(home) / "Library" / "Application Support" / "minecraft";
    return P(home) / ".minecraft";
}

fs::path config_dir_for(HostOs os, const fs::path& exeDir, const fs::path& dataDir) {
    if (os != HostOs::MacOS) return exeDir;
    std::error_code ec;
    if (fs::exists(exeDir / "portable.txt", ec)) return exeDir;  // taşınabilir kurulum: her şey exe yanında
    return dataDir;
}

fs::path data_dir() {
    static const fs::path dir = [] {
        const fs::path exe = exe_dir();
        fs::path d = data_dir_for(exe, host_os(), env_utf8);
        std::error_code ec;
        fs::create_directories(d, ec);
        if (ec || !fs::is_directory(d, ec)) return exe;  // yazılamıyorsa eski davranış
        return d;
    }();
    return dir;
}

fs::path data_file(const char* name) { return data_dir() / name; }

int migrate_generated_files() {
    const fs::path from = exe_dir(), to = data_dir();
    std::error_code ec;
    if (fs::equivalent(from, to, ec)) return 0;
    int moved = 0;
    for (int i = 0; kGeneratedFiles[i]; ++i) {
        const fs::path src = from / kGeneratedFiles[i];
        if (!fs::is_regular_file(src, ec)) continue;
        const fs::path dst = to / kGeneratedFiles[i];
        fs::remove(dst, ec);
        fs::rename(src, dst, ec);  // aynı sürücü değilse kopyala + sil
        if (ec) {
            ec.clear();
            if (!fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec)) continue;
            fs::remove(src, ec);
        }
        ++moved;
    }
    fs::remove(from / "gfx-probe.json.tmp", ec);
    return moved;
}

fs::path exe_path() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return fs::path(std::wstring(buf, n));
#elif defined(__APPLE__)
    return mac_exe_path();
#else
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    return n > 0 ? fs::path(std::string(buf, n)) : fs::path();
#endif
}

#ifdef _WIN32
// CommandLineToArgvW / MSVCRT kurallarına göre tek argümanı tırnaklar.
static void append_quoted(std::wstring& cmd, const std::wstring& a) {
    if (!cmd.empty()) cmd += L' ';
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        cmd += a;
        return;
    }
    cmd += L'"';
    for (std::size_t i = 0;; ++i) {
        std::size_t bs = 0;
        while (i < a.size() && a[i] == L'\\') ++i, ++bs;
        if (i == a.size()) {
            cmd.append(bs * 2, L'\\');
            break;
        }
        if (a[i] == L'"') {
            cmd.append(bs * 2 + 1, L'\\');
            cmd += L'"';
        } else {
            cmd.append(bs, L'\\');
            cmd += a[i];
        }
    }
    cmd += L'"';
}
#endif

long spawn_detached(const std::vector<std::string>& argv, const fs::path& cwd, const fs::path& logPath,
                    std::string& err, bool aboveNormal, ProcHandle* handleOut) {
    if (handleOut) *handleOut = 0;
    if (argv.empty()) {
        err = "bos komut";
        return 0;
    }
#ifdef _WIN32
    std::wstring cmd;
    for (const auto& a : argv) append_quoted(cmd, widen(a));
    if (cmd.size() >= 32767) {
        err = "komut satiri cok uzun (" + std::to_string(cmd.size()) + " karakter)";
        return 0;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE log = CreateFileW(logPath.wstring().c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    if (log != INVALID_HANDLE_VALUE) {
        si.dwFlags    = STARTF_USESTDHANDLES;
        si.hStdInput  = nullptr;
        si.hStdOutput = log;
        si.hStdError  = log;
    }
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, log != INVALID_HANDLE_VALUE,
                                   CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_UNICODE_ENVIRONMENT |
                                       (aboveNormal ? ABOVE_NORMAL_PRIORITY_CLASS : 0),
                                   nullptr,
                                   cwd.wstring().c_str(), &si, &pi);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) {
        err = "CreateProcess hatasi " + std::to_string(GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    if (handleOut) *handleOut = static_cast<ProcHandle>(reinterpret_cast<std::intptr_t>(pi.hProcess));
    else CloseHandle(pi.hProcess);
    return static_cast<long>(pi.dwProcessId);
#else
    (void)aboveNormal;  // Linux: nice düşürmek ayrıcalık ister, öncelik değiştirilmez
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, logPath.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    posix_spawn_file_actions_addchdir_np(&fa, cwd.c_str());
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);  // launcher kapansa da oyun sürer
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, args[0], &fa, &at, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (rc != 0) {
        err = "posix_spawn hatasi " + std::to_string(rc);
        return 0;
    }
    if (handleOut) *handleOut = static_cast<ProcHandle>(pid);
    return static_cast<long>(pid);
#endif
}

bool wait_process(ProcHandle h, int& exitCode) {
    exitCode = 0;
    if (h == 0) return false;
#ifdef _WIN32
    HANDLE p = reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(h));
    const bool ok = WaitForSingleObject(p, INFINITE) == WAIT_OBJECT_0;
    DWORD code = 0;
    const bool got = ok && GetExitCodeProcess(p, &code);
    CloseHandle(p);
    exitCode = static_cast<int>(code);
    return got;
#else
    int st = 0;
    pid_t r;
    do r = waitpid(static_cast<pid_t>(h), &st, 0);
    while (r < 0 && errno == EINTR);
    if (r < 0) return false;
    if (WIFEXITED(st)) exitCode = WEXITSTATUS(st);
    else if (WIFSIGNALED(st)) exitCode = 128 + WTERMSIG(st);
    return true;
#endif
}

bool wait_process_for(ProcHandle h, int timeoutMs, int& exitCode) {
    exitCode = 0;
    if (h == 0) return false;
#ifdef _WIN32
    HANDLE p = reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(h));
    const DWORD w = WaitForSingleObject(p, static_cast<DWORD>(timeoutMs));
    DWORD code = 0;
    bool got = false;
    if (w == WAIT_OBJECT_0) {
        got = GetExitCodeProcess(p, &code) != 0;
    } else {
        TerminateProcess(p, 1);
        WaitForSingleObject(p, 2000);
    }
    CloseHandle(p);
    exitCode = static_cast<int>(code);
    return got;
#else
    const pid_t pid = static_cast<pid_t>(h);
    int st = 0;
    for (int waited = 0;; waited += 10) {
        const pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) break;
        if (r < 0 && errno != EINTR) return false;
        if (waited >= timeoutMs) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
            return false;
        }
        usleep(10000);
    }
    if (WIFEXITED(st)) exitCode = WEXITSTATUS(st);
    else if (WIFSIGNALED(st)) exitCode = 128 + WTERMSIG(st);
    return true;
#endif
}

} // namespace hl

namespace hl {
// v5.1 karşılama sihirbazı: fiziksel bellek (MB); okunamazsa 0.
long long total_ram_mb() {
#ifdef _WIN32
    MEMORYSTATUSEX m;
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return 0;
    return static_cast<long long>(m.ullTotalPhys / (1024ull * 1024ull));
#elif defined(__APPLE__)
    std::uint64_t mem = 0;
    std::size_t n = sizeof(mem);
    if (sysctlbyname("hw.memsize", &mem, &n, nullptr, 0) != 0) return 0;
    return static_cast<long long>(mem / (1024ull * 1024ull));
#else
    const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
    if (pages <= 0 || size <= 0) return 0;
    return static_cast<long long>(pages) * size / (1024 * 1024);
#endif
}
bool poll_process(ProcHandle h, int& exitCode) {
    exitCode = 0;
    if (h == 0) return true;
#ifdef _WIN32
    HANDLE p = reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(h));
    if (WaitForSingleObject(p, 0) != WAIT_OBJECT_0) return false;
    DWORD code = 0;
    GetExitCodeProcess(p, &code);
    CloseHandle(p);
    exitCode = static_cast<int>(code);
    return true;
#else
    int st = 0;
    const pid_t r = waitpid(static_cast<pid_t>(h), &st, WNOHANG);
    if (r == 0) return false;
    if (r > 0) exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : 0;
    return true;
#endif
}

void kill_process(ProcHandle h) {
    if (h == 0) return;
#ifdef _WIN32
    HANDLE p = reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(h));
    TerminateProcess(p, 1);
    WaitForSingleObject(p, 2000);
    CloseHandle(p);
#else
    const pid_t pid = static_cast<pid_t>(h);
    kill(pid, SIGKILL);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
#endif
}

fs::path downloads_dir() {
#ifdef _WIN32
    // shell32/ole32 çalışma anında bağlanır: platform.cpp'yi kullanan testler ek kütüphane istemesin.
    using GetKf = HRESULT(WINAPI*)(const GUID&, DWORD, HANDLE, PWSTR*);
    static const GUID kDownloads = {0x374de290, 0x123f, 0x4565, {0x91, 0x64, 0x39, 0xc4, 0x92, 0x5e, 0x46, 0x7b}};
    using MemFree = void(WINAPI*)(LPVOID);
    fs::path out;
    HMODULE sh = LoadLibraryW(L"shell32.dll"), ole = LoadLibraryW(L"ole32.dll");
    auto kf = sh ? reinterpret_cast<GetKf>(reinterpret_cast<void*>(GetProcAddress(sh, "SHGetKnownFolderPath"))) : nullptr;
    auto mf = ole ? reinterpret_cast<MemFree>(reinterpret_cast<void*>(GetProcAddress(ole, "CoTaskMemFree"))) : nullptr;
    PWSTR w = nullptr;
    if (kf && SUCCEEDED(kf(kDownloads, 0, nullptr, &w)) && w) out = fs::path(w);
    if (w && mf) mf(w);
    if (out.empty())
        if (const wchar_t* up = _wgetenv(L"USERPROFILE")) out = fs::path(up) / L"Downloads";
    return out;
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    return (home ? fs::path(home) : fs::path("/tmp")) / "Downloads";
#else
    const char* home = std::getenv("HOME");
    const fs::path h = home ? fs::path(home) : fs::path("/tmp");
    std::string cfg;
    const char* xc = std::getenv("XDG_CONFIG_HOME");
    // user-dirs.dirs: XDG_DOWNLOAD_DIR="$HOME/İndirilenler"
    if (read_text((xc && *xc ? fs::path(xc) : h / ".config") / "user-dirs.dirs", cfg)) {
        const std::size_t k = cfg.find("XDG_DOWNLOAD_DIR=\"");
        if (k != std::string::npos) {
            const std::size_t a = k + 18, b = cfg.find('"', a);
            std::string v = cfg.substr(a, b == std::string::npos ? std::string::npos : b - a);
            if (v.rfind("$HOME", 0) == 0) v = h.string() + v.substr(5);
            if (!v.empty() && v[0] == '/') return fs::path(v);
        }
    }
    return h / "Downloads";
#endif
}

} // namespace hl
