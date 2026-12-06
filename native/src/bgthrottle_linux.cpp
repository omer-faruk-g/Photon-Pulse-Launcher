// bgthrottle_linux.cpp — Arka plan süreç kısıcının Linux karşılığı (bkz. bgthrottle.h).
// Yalnızca askıya alma: SIGSTOP / SIGCONT. Süreçler /proc'tan okunur; yalnızca aynı kullanıcının süreçleri,
// sistem dizinlerindeki çalıştırılabilirler ve sabit yasak liste reddedilir. Ön plan: X11 _NET_ACTIVE_WINDOW +
// _NET_WM_PID (libX11 dlopen ile; yoksa kısıcı kapalı). Kayıt tablosu statik (heap yok); tabloyu yalnızca worker
// (ya da thread yokken çağıran tek thread) değiştirir.
#include "bgthrottle.h"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hybrid {
namespace {

constexpr int          kNameLen  = 64;
constexpr int          kPathLen  = 4096;
constexpr std::uint8_t kFlagSusp = 4;     // Windows ile aynı bit
constexpr long         kPollMs   = 250;   // ön plan yoklaması
constexpr long         kRescanMs = 2000;  // ön plandayken yeni açılan süreçler için tarama

struct Entry {
    int                pid;
    unsigned long long start;  // /proc/<pid>/stat alan 22: PID yeniden kullanımına karşı geri alırken eşleşmeli
    std::uint8_t       flags;
};

// Kullanıcı listesinde olsa bile asla dokunulmayan süreçler (oturum, ses, kabuk, JVM).
const char* const kDeny[] = {
    "systemd", "init", "xorg", "xwayland", "gnome-shell", "mutter", "kwin_x11", "kwin_wayland", "plasmashell",
    "sway", "hyprland", "weston", "pipewire", "pipewire-pulse", "wireplumber", "pulseaudio", "dbus-daemon",
    "dbus-broker", "polkitd", "gdm", "sddm", "lightdm", "sshd", "login", "sudo", "su", "bash", "sh", "zsh",
    "fish", "xdg-desktop-portal", "java", "javaw"};
// Bu dizinlerdeki çalıştırılabilirler (sistem servisleri) reddedilir.
const char* const kDenyDirs[] = {"/usr/lib/systemd/", "/lib/systemd/", "/usr/libexec/", "/usr/sbin/", "/sbin/",
                                 "/usr/lib/xorg/"};

char  g_susp[kBgMaxNames][kNameLen];
int   g_suspN = 0;
char  g_statePath[kPathLen];

Entry         g_tab[kBgMaxEntries];
int           g_n = 0;
std::uint8_t* g_counters = nullptr;
char          g_io[kBgMaxEntries * 48];  // durum dosyası tamponu (statik)

pthread_t       g_thread;
pthread_mutex_t g_mu   = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  g_cv   = PTHREAD_COND_INITIALIZER;
bool            g_stop = false;   // g_mu altında
int             g_running = 0;    // __atomic

// ---- X11 (dlopen; bağlantı-zamanı bağımlılığı yok) ----
using XDisplay = void;
using XWindow  = unsigned long;
using XAtom    = unsigned long;
using XErrFn   = int (*)(XDisplay*, void*);
struct X11 {
    void*     lib = nullptr;
    XDisplay* dpy = nullptr;
    XWindow   root = 0;
    XAtom     active = 0, wmPid = 0;
    XDisplay* (*open)(const char*) = nullptr;
    int (*close)(XDisplay*) = nullptr;
    XAtom (*atom)(XDisplay*, const char*, int) = nullptr;
    int (*prop)(XDisplay*, XWindow, XAtom, long, long, int, XAtom, XAtom*, int*, unsigned long*, unsigned long*,
                unsigned char**) = nullptr;
    int (*xfree)(void*) = nullptr;
    XWindow (*rootOf)(XDisplay*) = nullptr;
    XErrFn (*setErr)(XErrFn) = nullptr;
} g_x;
XErrFn g_prevErr = nullptr;
constexpr XAtom kXaCardinal = 6, kXaWindow = 33;

// Yalnızca bizim bağlantımızın hataları yutulur (kapanmış pencere = BadWindow); diğerleri önceki işleyiciye gider.
// Varsayılan Xlib işleyicisi hata olunca süreci sonlandırır: oyunu öldürmesin.
int on_xerror(XDisplay* d, void* ev) {
    if (d == g_x.dpy) return 0;
    return g_prevErr ? g_prevErr(d, ev) : 0;
}

template <class F>
bool sym(F& out, const char* name) {
    out = reinterpret_cast<F>(dlsym(g_x.lib, name));
    return out != nullptr;
}

bool x11_open() {
    if (!std::getenv("DISPLAY")) return false;  // yalnızca Wayland: ön plan okunamaz
    g_x.lib = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (!g_x.lib) return false;
    if (!sym(g_x.open, "XOpenDisplay") || !sym(g_x.close, "XCloseDisplay") || !sym(g_x.atom, "XInternAtom") ||
        !sym(g_x.prop, "XGetWindowProperty") || !sym(g_x.xfree, "XFree") || !sym(g_x.rootOf, "XDefaultRootWindow") ||
        !sym(g_x.setErr, "XSetErrorHandler") || !(g_x.dpy = g_x.open(nullptr))) {
        dlclose(g_x.lib);
        g_x = X11{};
        return false;
    }
    g_x.root   = g_x.rootOf(g_x.dpy);
    g_x.active = g_x.atom(g_x.dpy, "_NET_ACTIVE_WINDOW", 1);
    g_x.wmPid  = g_x.atom(g_x.dpy, "_NET_WM_PID", 1);
    if (!g_x.active || !g_x.wmPid) {  // EWMH desteklemeyen pencere yöneticisi
        g_x.close(g_x.dpy);
        dlclose(g_x.lib);
        g_x = X11{};
        return false;
    }
    g_prevErr = g_x.setErr(on_xerror);
    return true;
}

void x11_close() {
    if (!g_x.dpy) return;
    XErrFn cur = g_x.setErr(g_prevErr);
    if (cur != on_xerror) g_x.setErr(cur);  // o arada başkası değiştirdiyse onunkini koru
    g_x.close(g_x.dpy);
    dlclose(g_x.lib);
    g_x = X11{};
}

// Pencerenin tek elemanlı 32 bit özelliği (Window / CARDINAL). Yoksa 0.
unsigned long x11_prop(XWindow w, XAtom name, XAtom type) {
    XAtom at = 0;
    int fmt = 0;
    unsigned long n = 0, after = 0;
    unsigned char* data = nullptr;
    unsigned long v = 0;
    if (g_x.prop(g_x.dpy, w, name, 0, 1, 0, type, &at, &fmt, &n, &after, &data) == 0 && data) {
        if (at == type && fmt == 32 && n >= 1) v = *reinterpret_cast<unsigned long*>(data);  // Xlib: format 32 = long
        g_x.xfree(data);
    }
    return v;
}

bool foreground_is_ours() {
    const XWindow w = x11_prop(g_x.root, g_x.active, kXaWindow);
    return w && x11_prop(w, g_x.wmPid, kXaCardinal) == static_cast<unsigned long>(getpid());
}

// ---- /proc ----
long now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

int read_file(const char* path, char* buf, int cap) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    int len = 0;
    for (ssize_t r; len < cap - 1 && (r = read(fd, buf + len, cap - 1 - len)) != 0;) {
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        len += static_cast<int>(r);
    }
    close(fd);
    buf[len] = 0;
    return len;
}

// /proc/<pid>/stat: "pid (comm) S ppid ..."; comm boşluk/parantez içerebilir: son ')' sonrası alanlar sayılır.
// state: alan 3, start: alan 22. Süreç yoksa ya da zombi ise false.
bool proc_stat(int pid, unsigned long long* start, char* state = nullptr) {
    char path[64], buf[1024];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    if (read_file(path, buf, sizeof(buf)) <= 0) return false;
    char* p = std::strrchr(buf, ')');
    if (!p || p[1] != ' ') return false;
    p += 2;
    const char st = *p;
    if (st == 'Z' || st == 'X') return false;
    for (int field = 3; field < 22; ++field) {  // alan 22'nin başına ilerle
        while (*p && *p != ' ') ++p;
        if (!*p) return false;
        ++p;
    }
    char* end = nullptr;
    *start = std::strtoull(p, &end, 10);
    if (end == p) return false;
    if (state) *state = st;
    return true;
}

bool denied(const char* n) {
    for (const char* d : kDeny)
        if (strcasecmp(n, d) == 0) return true;
    return false;
}

bool system_path(const char* exe) {
    for (const char* d : kDenyDirs)
        if (std::strncmp(exe, d, std::strlen(d)) == 0) return true;
    return false;
}

// "a.exe, B" -> küçük harf, kırpılmış, ".exe" soneki atılmış adlar. Yasak/uzun/boş adlar atlanır.
int parse_list(const char* s, char (*out)[kNameLen], int& n) {
    n = 0;
    if (!s) return 0;
    while (*s) {
        while (*s == ',' || std::isspace(static_cast<unsigned char>(*s))) ++s;
        const char* b = s;
        while (*s && *s != ',') ++s;
        const char* e = s;
        while (e > b && std::isspace(static_cast<unsigned char>(e[-1]))) --e;
        if (e - b > 4 && strncasecmp(e - 4, ".exe", 4) == 0) e -= 4;
        const std::size_t len = static_cast<std::size_t>(e - b);
        if (len == 0 || len >= kNameLen || n >= kBgMaxNames) continue;
        for (std::size_t i = 0; i < len; ++i) out[n][i] = static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
        out[n][len] = 0;
        if (!denied(out[n])) ++n;
    }
    return n;
}

bool in_list(const char* name, const char (*list)[kNameLen], int n) {
    for (int i = 0; i < n; ++i)
        if (strcasecmp(name, list[i]) == 0) return true;
    return false;
}

void publish_counts() {
    if (!g_counters) return;
    int s = 0;
    for (int i = 0; i < g_n; ++i) s += (g_tab[i].flags & kFlagSusp) ? 1 : 0;
    __atomic_store_n(reinterpret_cast<std::int32_t*>(g_counters), g_n, __ATOMIC_RELAXED);
    __atomic_store_n(reinterpret_cast<std::int32_t*>(g_counters + 4), s, __ATOMIC_RELAXED);
}

// Biçim: satır başına "pid start flags". Tablo boşsa dosya silinir.
void save_state() {
    if (!g_statePath[0]) return;
    if (g_n == 0) {
        unlink(g_statePath);
        return;
    }
    int len = 0;
    for (int i = 0; i < g_n; ++i)
        len += std::snprintf(g_io + len, sizeof(g_io) - len, "%d %llu %u\n", g_tab[i].pid, g_tab[i].start,
                             static_cast<unsigned>(g_tab[i].flags));
    const int fd = open(g_statePath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return;
    for (int off = 0; off < len;) {
        const ssize_t w = write(fd, g_io + off, len - off);
        if (w <= 0) break;
        off += static_cast<int>(w);
    }
    close(fd);
}

// Geri alır. Süreç kapanmışsa ya da PID başka sürece geçmişse (başlangıç zamanı farklı) dokunmaz.
bool restore_entry(const Entry& e) {
    unsigned long long st = 0;
    if (!proc_stat(e.pid, &st) || st != e.start) return false;
    if (e.flags & kFlagSusp) kill(e.pid, SIGCONT);
    return true;
}

bool prune_dead() {
    bool changed = false;
    for (int i = 0; i < g_n;) {
        unsigned long long st = 0;
        if (proc_stat(g_tab[i].pid, &st) && st == g_tab[i].start) {
            ++i;
        } else {
            g_tab[i] = g_tab[--g_n];
            changed = true;
        }
    }
    return changed;
}

bool known(int pid, unsigned long long start) {
    for (int i = 0; i < g_n; ++i)
        if (g_tab[i].pid == pid && g_tab[i].start == start) return true;
    return false;
}

void* worker(void*) {
    bool applied = false;
    long lastScan = 0;
    pthread_mutex_lock(&g_mu);
    while (!g_stop) {
        timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += kPollMs * 1000000L;
        if (until.tv_nsec >= 1000000000L) {
            until.tv_sec += 1;
            until.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&g_cv, &g_mu, &until);
        if (g_stop) break;
        pthread_mutex_unlock(&g_mu);
        if (foreground_is_ours()) {
            const long now = now_ms();
            if (!applied || now - lastScan >= kRescanMs) {
                bg_apply_once();
                lastScan = now;
                applied  = true;
            }
        } else if (applied) {
            bg_restore_all();
            applied = false;
        }
        pthread_mutex_lock(&g_mu);
    }
    pthread_mutex_unlock(&g_mu);
    return nullptr;
}

} // namespace

int bg_configure(const bg_char* eco, const bg_char* suspend, const bg_char* statePath) {
    (void)eco;  // Linux'ta uygulanmaz: nice artışı root'suz geri alınamaz
    parse_list(suspend, g_susp, g_suspN);
    g_statePath[0] = 0;
    if (statePath && std::strlen(statePath) < kPathLen) std::strcpy(g_statePath, statePath);
    return g_suspN;
}

int bg_apply_once() {
    bool changed = prune_dead();
    DIR* d = opendir("/proc");
    if (d) {
        const int  self = getpid();
        const uid_t me  = geteuid();
        char path[64], exe[kPathLen];
        for (dirent* de; (de = readdir(d)) != nullptr && g_n < kBgMaxEntries;) {
            char* end = nullptr;
            const long pid = std::strtol(de->d_name, &end, 10);
            if (*end || pid <= 1 || pid == self) continue;
            std::snprintf(path, sizeof(path), "/proc/%ld", pid);
            struct stat sb;
            if (stat(path, &sb) != 0 || sb.st_uid != me) continue;  // yalnızca aynı kullanıcı
            std::snprintf(path, sizeof(path), "/proc/%ld/exe", pid);
            const ssize_t n = readlink(path, exe, sizeof(exe) - 1);
            if (n <= 0) continue;  // çekirdek thread'i / erişim yok
            exe[n] = 0;
            if (char* del = std::strstr(exe, " (deleted)")) *del = 0;  // güncellenmiş ikili
            const char* slash = std::strrchr(exe, '/');
            const char* name  = slash ? slash + 1 : exe;
            if (denied(name) || !in_list(name, g_susp, g_suspN) || system_path(exe)) continue;
            Entry e{};
            e.pid = static_cast<int>(pid);
            if (!proc_stat(e.pid, &e.start) || known(e.pid, e.start)) continue;
            if (kill(e.pid, SIGSTOP) == 0) {
                e.flags = kFlagSusp;
                g_tab[g_n++] = e;
                changed = true;
            }
        }
        closedir(d);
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
    if (read_file(g_statePath, g_io, sizeof(g_io)) < 0) return 0;
    int restored = 0;
    char* p = g_io;
    while (*p) {
        unsigned long long v[3];
        int k = 0;
        for (; k < 3; ++k) {
            char* end = nullptr;
            v[k] = std::strtoull(p, &end, 10);
            if (end == p) break;
            p = end;
        }
        while (*p && *p != '\n') ++p;
        if (*p) ++p;
        if (k != 3) continue;
        const Entry e{static_cast<int>(v[0]), v[1], static_cast<std::uint8_t>(v[2])};
        if (restore_entry(e)) ++restored;
    }
    unlink(g_statePath);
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
    int expected = 0;
    if (!__atomic_compare_exchange_n(&g_running, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return -1;
    if (!x11_open()) {
        __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
        return -3;
    }
    g_counters = counters;
    g_stop     = false;
    if (pthread_create(&g_thread, nullptr, worker, nullptr) != 0) {
        x11_close();
        g_counters = nullptr;
        __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
        return -2;
    }
    return 0;
}

void bg_stop() {
    int expected = 1;
    if (!__atomic_compare_exchange_n(&g_running, &expected, 0, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&g_mu);
    g_stop = true;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    pthread_join(g_thread, nullptr);
    x11_close();
    bg_restore_all();
    g_counters = nullptr;
}

// exit() sırasında diğer thread'ler hâlâ çalışır (Windows DllMain'den farklı): worker'ı durdurup beklemek güvenli.
void bg_emergency_restore() {
    bg_stop();
}

} // namespace hybrid
