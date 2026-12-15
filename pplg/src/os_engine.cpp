// os_engine.cpp — os_engine.h. Alt süreçler pplg ile birlikte ölür: Windows'ta iş nesnesi (KILL_ON_JOB_CLOSE),
// Linux'ta PR_SET_PDEATHSIG. Böylece launcher pplg'yi kapattığında Defender/ClamAV taraması da durur.
#include "os_engine.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <thread>

#include "fsutil.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace pplg {
namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

// v6.4: alt süreç çıktısı en çok bu kadar tutulur (fazlası atılır, süreç yine sonuna kadar beklenir).
constexpr std::size_t kMaxOutput = 32u << 20;

void append_capped(std::string& out, const char* buf, std::size_t n) {
    if (out.size() < kMaxOutput) out.append(buf, std::min(n, kMaxOutput - out.size()));
}

// Komutu çalıştırır, stdout+stderr'i toplar. Dönüş: çıkış kodu, -1 başlatılamadı, -2 iptal.
int run_capture(const std::vector<std::string>& argv, std::string& out, const std::function<bool()>& cancelled) {
#ifdef _WIN32
    std::wstring cmd;
    for (const std::string& a : argv) {
        const std::wstring w = from_utf8(a).native();
        if (!cmd.empty()) cmd += L' ';
        cmd += quote_windows_arg(w);  // v6.4: sondaki "\" sonraki argümanı yutmasın
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr, si.hStdError = wr, si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    const BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr,
                                   &si, &pi);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd);
        if (job) CloseHandle(job);
        return -1;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    char buf[4096];
    int rc = -2;
    for (;;) {
        DWORD avail = 0;
        if (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD got = 0;
            if (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) append_capped(out, buf, got);
            continue;
        }
        if (cancelled && cancelled()) {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) {
            DWORD got = 0;
            while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail > 0 &&
                   ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0)
                append_capped(out, buf, got);
            DWORD code = 0;
            GetExitCodeProcess(pi.hProcess, &code);
            rc = static_cast<int>(code);
            break;
        }
    }
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    if (job) CloseHandle(job);
    return rc;
#else
    int fds[2];
    if (pipe(fds) != 0) return -1;
    const pid_t pid = fork();
    if (pid < 0) return close(fds[0]), close(fds[1]), -1;
    if (pid == 0) {
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGKILL);  // macOS'ta karşılığı yok: iptalde run_capture alt süreci kendisi öldürür
#endif
        dup2(fds[1], 1), dup2(fds[1], 2);
        close(fds[0]), close(fds[1]);
        const int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) dup2(dn, 0);
        std::vector<char*> av;
        for (const std::string& a : argv) av.push_back(const_cast<char*>(a.c_str()));
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    close(fds[1]);
    char buf[4096];
    int rc = -2;
    for (;;) {
        pollfd p{fds[0], POLLIN, 0};
        if (poll(&p, 1, 100) > 0) {
            const ssize_t n = read(fds[0], buf, sizeof(buf));
            if (n > 0) {
                append_capped(out, buf, static_cast<std::size_t>(n));
                continue;
            }
        }
        if (cancelled && cancelled()) {
            kill(pid, SIGKILL);
            waitpid(pid, nullptr, 0);
            break;
        }
        int st = 0;
        if (waitpid(pid, &st, WNOHANG) == pid) {
            ssize_t n;
            while ((n = read(fds[0], buf, sizeof(buf))) > 0) append_capped(out, buf, static_cast<std::size_t>(n));
            rc = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
            break;
        }
    }
    close(fds[0]);
    return rc;
#endif
}

#ifdef _WIN32
fs::path find_mpcmdrun() {
    // Güncel platform sürümü ProgramData altında; yoksa Program Files'taki kopya.
    fs::path best;
    std::error_code ec;
    if (const char* pd = std::getenv("ProgramData")) {
        const fs::path plat = from_utf8(pd) / "Microsoft" / "Windows Defender" / "Platform";
        for (fs::directory_iterator it(plat, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path c = it->path() / "MpCmdRun.exe";
            if (fs::exists(c, ec) && (best.empty() || it->path().filename() > best.parent_path().filename())) best = c;
        }
    }
    if (best.empty())
        if (const char* pf = std::getenv("ProgramFiles")) {
            const fs::path c = from_utf8(pf) / "Windows Defender" / "MpCmdRun.exe";
            if (fs::exists(c, ec)) best = c;
        }
    return best;
}
#endif

} // namespace

std::vector<OsHit> parse_mpcmdrun(const std::string& out) {
    // Örnek blok:
    //   Threat                  : Trojan:Win32/Example
    //   Resources               : 1 total
    //       file                : C:\Users\a\Downloads\x.exe
    std::vector<OsHit> hits;
    std::string threat;
    std::size_t pos = 0;
    while (pos < out.size()) {
        std::size_t eol = out.find('\n', pos);
        if (eol == std::string::npos) eol = out.size();
        const std::string line = trim(out.substr(pos, eol - pos));
        pos = eol + 1;
        const std::size_t colon = line.find(" : ");
        if (colon == std::string::npos) continue;
        const std::string key = trim(line.substr(0, colon)), val = trim(line.substr(colon + 3));
        if (key == "Threat") threat = val;
        else if ((key == "file" || key == "containerfile") && !threat.empty()) hits.push_back({val, threat});
    }
    return hits;
}

std::string mpcmdrun_failure(const std::string& out) {
    // "[Failed][0x80004005] ..." ve/veya "CmdTool: Failed with hr = 0x80004005. Check ..."
    for (const char* mark : {"[Failed]", "Failed with hr"}) {
        const std::size_t at = out.find(mark);
        if (at == std::string::npos) continue;
        const std::size_t hx = out.find("0x", at);
        if (hx == std::string::npos) return "bilinmeyen hata";
        std::size_t e = hx + 2;
        while (e < out.size() && std::isxdigit(static_cast<unsigned char>(out[e]))) ++e;
        return out.substr(hx, e - hx);
    }
    return {};
}

std::vector<OsHit> parse_clamscan(const std::string& out) {
    // "/yol/dosya.jar: Win.Trojan.Example-1 FOUND"
    std::vector<OsHit> hits;
    std::size_t pos = 0;
    while (pos < out.size()) {
        std::size_t eol = out.find('\n', pos);
        if (eol == std::string::npos) eol = out.size();
        const std::string line = trim(out.substr(pos, eol - pos));
        pos = eol + 1;
        const std::string tail = " FOUND";
        if (line.size() <= tail.size() || line.compare(line.size() - tail.size(), tail.size(), tail) != 0) continue;
        const std::size_t sep = line.rfind(": ", line.size() - tail.size());
        if (sep == std::string::npos) continue;
        hits.push_back({line.substr(0, sep), line.substr(sep + 2, line.size() - tail.size() - sep - 2)});
    }
    return hits;
}

std::string find_clamscan(const std::string& pathEnv, const std::function<bool(const std::string&)>& isExec) {
    // PATH önce; macOS'ta Finder'dan açılan uygulamanın PATH'i /usr/bin:/bin:/usr/sbin:/sbin olduğundan Homebrew
    // (Apple Silicon /opt/homebrew, Intel /usr/local) ve MacPorts (/opt/local) klasörleri ayrıca denenir.
    std::size_t b = 0;
    while (b <= pathEnv.size()) {
        std::size_t e = pathEnv.find(':', b);
        if (e == std::string::npos) e = pathEnv.size();
        if (e > b && pathEnv[b] == '/') {
            const std::string c = pathEnv.substr(b, e - b) + "/clamscan";
            if (isExec(c)) return c;
        }
        b = e + 1;
    }
    for (const char* c : {"/opt/homebrew/bin/clamscan", "/usr/local/bin/clamscan", "/opt/local/bin/clamscan"})
        if (isExec(c)) return c;
    return {};
}

std::string quarantine_origin(const std::string& xattrValue) {
    // com.apple.quarantine biçimi: "bayraklar;zaman(hex);uygulama;UUID" (ör. "0083;676f1a2b;Safari;ABC-...").
    // Yalnızca indiren uygulama adı alınır; boşsa "bilinmiyor". Denetim karakterleri atılır, en çok 64 karakter.
    std::size_t a = xattrValue.find(';');
    if (a != std::string::npos) a = xattrValue.find(';', a + 1);
    std::string app;
    if (a != std::string::npos) {
        const std::size_t e = xattrValue.find(';', a + 1);
        app = xattrValue.substr(a + 1, e == std::string::npos ? std::string::npos : e - a - 1);
    }
    std::string out;
    for (char c : app)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F && out.size() < 64) out += c;
    return out.empty() ? std::string("bilinmiyor") : out;
}

OsResult os_scan(const std::vector<fs::path>& targets, const std::function<bool()>& cancelled) {
    OsResult r;
#ifdef _WIN32
    r.engine = "defender";
    const fs::path mp = find_mpcmdrun();
    if (mp.empty()) return r.note = "MpCmdRun.exe bulunamadi", r;
    r.available = true;
    for (const fs::path& t : targets) {
        std::string out;
        const int rc = run_capture({to_utf8(mp), "-Scan", "-ScanType", "3", "-File", to_utf8(t), "-DisableRemediation"}, out,
                                   cancelled);
        if (rc == -2) return r.note = "iptal", r;
        if (rc == -1) return r.note = "MpCmdRun baslatilamadi", r;
        if (rc != 0 && rc != 2) {
            // Örn. 0x800106ba: Defender kapalı (başka bir antivirüs etkin) ya da hizmet çalışmıyor.
            r.note = "Defender kullanilamiyor (kod " + std::to_string(rc) + ")";
            return r;
        }
        std::vector<OsHit> hs = parse_mpcmdrun(out);
        if (rc == 2 && hs.empty()) {
            const std::string fail = mpcmdrun_failure(out);
            if (!fail.empty()) return r.note = "Defender kullanilamiyor (" + fail + ")", r;
        }
        if (rc == 2 && hs.empty()) hs.push_back({to_utf8(t), "Defender: tehdit bulundu"});  // biçim değişirse yine de bildir
        for (OsHit& h : hs) r.hits.push_back(std::move(h));
    }
    r.ran = true;
#else
    r.engine = "clamav";
    const char* pe = std::getenv("PATH");
    const std::string clam = find_clamscan(pe ? pe : "", [](const std::string& c) {
        struct stat st {};
        return stat(c.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(c.c_str(), X_OK) == 0;
    });
    if (clam.empty()) return r.note = "clamscan yuklu degil", r;
    std::string probe;
    if (run_capture({clam, "--version"}, probe, cancelled) != 0) return r.note = "clamscan calismadi", r;
    r.available = true;
    std::vector<std::string> argv = {clam, "-r", "--infected", "--no-summary", "--stdout"};
    for (const fs::path& t : targets) argv.push_back(to_utf8(t));
    std::string out;
    const int rc = run_capture(argv, out, cancelled);
    if (rc == -2) return r.note = "iptal", r;
    if (rc != 0 && rc != 1) return r.note = "clamscan hatasi (kod " + std::to_string(rc) + ")", r;
    r.hits = parse_clamscan(out);
    r.ran = true;
#endif
    return r;
}

} // namespace pplg
