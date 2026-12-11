// net.cpp — bkz. net.h
#include "net.h"

#include <cerrno>
#include <vector>

#include "launch.h"
#include "platform.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace hl {
namespace {

// Modrinth API kuralı: istemciyi tanıtan User-Agent (anahtar değil, yalnızca ad).
std::string user_agent() { return std::string("omer-faruk-g/Photon-Pulse-Launcher/") + kLauncherVersion; }

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
#endif

} // namespace

bool https_post_json(const std::string& host, const std::string& path, const std::string& body, std::string& out,
                     std::string& err) {
    out.clear();
#ifdef _WIN32
    bool ok = false;
    DWORD status = 0, sz = sizeof(status);
    HINTERNET s = WinHttpOpen(widen(user_agent()).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = nullptr, r = nullptr;
    if (!s) {
        err = "WinHttpOpen hatasi " + std::to_string(GetLastError());
        return false;
    }
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 15000);
    c = WinHttpConnect(s, widen(host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (c) r = WinHttpOpenRequest(c, L"POST", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (r && WinHttpSendRequest(r, L"Content-Type: application/json\r\n", static_cast<DWORD>(-1L),
                                const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                                static_cast<DWORD>(body.size()), 0) &&
        WinHttpReceiveResponse(r, nullptr) &&
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX)) {
        ok = true;
        for (DWORD avail = 0; WinHttpQueryDataAvailable(r, &avail) && avail > 0;) {
            std::vector<char> buf(avail);
            DWORD got = 0;
            if (!WinHttpReadData(r, buf.data(), avail, &got)) {
                ok = false;
                break;
            }
            out.append(buf.data(), got);
        }
    }
    if (!ok) err = "baglanti hatasi " + std::to_string(GetLastError());
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    if (ok && (status < 200 || status >= 300)) {
        err = "HTTP " + std::to_string(status);
        ok = false;
    }
    return ok;
#else
    const std::string curl = find_in_path("curl");
    if (curl.empty()) {
        err = "curl bulunamadi (PATH)";
        return false;
    }
    // Son satıra HTTP durum kodu eklenir; gövde komut satırından (yalnızca onaltılık özetler, kabuk yok).
    const std::string ua = "User-Agent: " + user_agent();
    const std::string url = "https://" + host + path;
    std::vector<std::string> argv = {curl,  "-sS",         "--max-time", "20", "--proto", "=https", "-X", "POST",
                                     "-H",  "Content-Type: application/json", "-H", ua, "--data-binary", body,
                                     "-w",  "\n%{http_code}", url};
    std::vector<char*> args;
    for (auto& a : argv) args.push_back(a.data());
    args.push_back(nullptr);
    int fd[2];
    if (pipe(fd) != 0) {
        err = "pipe hatasi";
        return false;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, args[0], &fa, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (rc != 0) {
        close(fd[0]);
        err = "curl baslatilamadi (" + std::to_string(rc) + ")";
        return false;
    }
    char buf[8192];
    for (ssize_t n; (n = read(fd[0], buf, sizeof(buf))) != 0;) {
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        out.append(buf, static_cast<std::size_t>(n));
    }
    close(fd[0]);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    const std::size_t nl = out.rfind('\n');
    const std::string code = nl == std::string::npos ? out : out.substr(nl + 1);
    if (nl != std::string::npos) out.resize(nl);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
        err = "curl cikis kodu " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1) + " (ag yok ya da zaman asimi)";
        return false;
    }
    if (code.empty() || code[0] != '2') {
        err = "HTTP " + code;
        return false;
    }
    return true;
#endif
}

bool open_in_browser(const std::string& url, std::string& err) {
    if (url.rfind("https://", 0) != 0) {
        err = "yalnizca https adresi acilir";
        return false;
    }
#ifdef _WIN32
    const auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (rc <= 32) {
        err = "tarayici acilamadi (ShellExecute " + std::to_string(rc) + ")";
        return false;
    }
    return true;
#else
    const std::string xdg = find_in_path("xdg-open");
    if (xdg.empty()) {
        err = "xdg-open bulunamadi; adresi elle ac: " + url;
        return false;
    }
    return spawn_detached({xdg, url}, exe_dir(), "/dev/null", err) != 0;
#endif
}

} // namespace hl
