// bgthrottle_test_linux.cpp — Linux kısıcı testi: kendini bg_dummy_susp / bg_dummy_eco adıyla kopyalayıp çocuk süreç
// olarak çalıştırır; çocuklar paylaşılan dosyadaki sayaçlarını artırır. Askıya alma = sayaç durur + /proc durumu 'T'.
#include "bgthrottle.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int g_fail = 0, g_pass = 0;
void check(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "OK" : "HATA", what);
    ok ? ++g_pass : ++g_fail;
}

long long* g_cnt = nullptr;
char g_dir[64], g_state[128], g_counter[128];

long long cnt(int i) { return __atomic_load_n(&g_cnt[i], __ATOMIC_RELAXED); }

bool advancing(int i) {
    const long long a = cnt(i);
    usleep(150 * 1000);
    return cnt(i) != a;
}

char state_of(pid_t pid) {
    char path[64], buf[512];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    FILE* f = std::fopen(path, "r");
    if (!f) return '?';
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = 0;
    const char* p = std::strrchr(buf, ')');
    return p && p[1] == ' ' ? p[2] : '?';
}

// SIGSTOP eşzamansızdır: kill() döndüğünde hedef başka bir çekirdekte hâlâ çalışıyor olabilir ('R').
// Durum değişimi en çok 1 s beklenir; beklenen durum yine birebir doğrulanır.
char wait_state(pid_t pid, char want) {
    char st = state_of(pid);
    for (int i = 0; i < 100 && st != want; ++i) {
        usleep(10 * 1000);
        st = state_of(pid);
    }
    return st;
}

bool file_exists(const char* p) { return access(p, F_OK) == 0; }

bool copy_self(const char* dst) {
    char self[4096];
    const ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n <= 0) return false;
    self[n] = 0;
    const int in = open(self, O_RDONLY), out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    if (in < 0 || out < 0) return false;
    char buf[65536];
    for (ssize_t r; (r = read(in, buf, sizeof(buf))) > 0;)
        if (write(out, buf, r) != r) return false;
    close(in);
    close(out);
    return true;
}

pid_t spawn(const char* exe, const char* idx) {
    const pid_t pid = fork();
    if (pid == 0) {
        execl(exe, exe, "child", g_counter, idx, static_cast<char*>(nullptr));
        _exit(127);
    }
    return pid;
}

int child(const char* counterPath, int idx) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);  // test bitince/çökünce çocuklar kalmasın
    const int fd = open(counterPath, O_RDWR);
    if (fd < 0) return 1;
    auto* c = static_cast<long long*>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (c == MAP_FAILED) return 1;
    for (;;) {
        __atomic_fetch_add(&c[idx], 1, __ATOMIC_RELAXED);
        usleep(1000);
    }
}

// Durum dosyasındaki başlangıç zamanını bozar (PID yeniden kullanımını taklit eder).
void corrupt_start() {
    char buf[256];
    FILE* f = std::fopen(g_state, "r");
    if (!f) return;
    int pid = 0;
    unsigned long long st = 0;
    unsigned fl = 0;
    const int k = std::fscanf(f, "%d %llu %u", &pid, &st, &fl);
    std::fclose(f);
    if (k != 3) return;
    std::snprintf(buf, sizeof(buf), "%d %llu %u\n", pid, st + 1, fl);
    f = std::fopen(g_state, "w");
    std::fputs(buf, f);
    std::fclose(f);
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 4 && std::strcmp(argv[1], "child") == 0) return child(argv[2], std::atoi(argv[3]));

    std::strcpy(g_dir, "/tmp/hybrid_bgXXXXXX");
    if (!mkdtemp(g_dir)) return 2;
    char susp[128], eco[128];
    std::snprintf(susp, sizeof(susp), "%s/bg_dummy_susp", g_dir);
    std::snprintf(eco, sizeof(eco), "%s/bg_dummy_eco", g_dir);
    std::snprintf(g_state, sizeof(g_state), "%s/bg_state.txt", g_dir);
    std::snprintf(g_counter, sizeof(g_counter), "%s/counters", g_dir);
    const int fd = open(g_counter, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || ftruncate(fd, 4096) != 0 || !copy_self(susp) || !copy_self(eco)) return 2;
    g_cnt = static_cast<long long*>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (g_cnt == MAP_FAILED) return 2;

    pid_t ps = spawn(susp, "0");
    const pid_t pe = spawn(eco, "1");
    usleep(200 * 1000);
    check(advancing(0) && advancing(1), "cocuk surecler calisiyor");

    // Eco Linux'ta uygulanmaz; "sh" ve "systemd" yasak listede; ".exe" soneki atılır.
    check(hybrid::bg_configure("bg_dummy_eco.exe, sh", "bg_dummy_susp.exe, systemd", g_state) == 1,
          "configure: yalnizca 1 askiya alma adi kabul (eco yok sayildi, yasaklar atlandi)");

    int s = -1;
    check(hybrid::bg_apply_once() == 1 && hybrid::bg_count(&s) == 1 && s == 1, "apply: 1 surec askida");
    check(wait_state(ps, 'T') == 'T', "askidaki surecin durumu 'T' (SIGSTOP)");
    check(!advancing(0), "askidaki surecin sayaci durdu");
    check(advancing(1), "eco listesindeki surece dokunulmadi");
    check(file_exists(g_state), "durum dosyasi yazildi");
    check(hybrid::bg_apply_once() == 1, "ikinci apply: ayni surec tekrar eklenmedi");

    hybrid::bg_restore_all();
    check(state_of(ps) != 'T' && advancing(0), "restore_all: surec devam ediyor (SIGCONT)");
    check(!file_exists(g_state), "restore_all: durum dosyasi silindi");

    // Çökme kurtarma: tabloyu geri almadan unut, sonraki açılış dosyadan geri alır.
    hybrid::bg_apply_once();
    hybrid::bg_forget();
    check(hybrid::bg_count(nullptr) == 0 && file_exists(g_state) && wait_state(ps, 'T') == 'T', "cokme taklidi: surec askida kaldi");
    check(hybrid::bg_recover() == 1 && advancing(0), "recover: durum dosyasindan geri alindi");
    check(!file_exists(g_state), "recover: durum dosyasi silindi");

    // PID yeniden kullanımı: başlangıç zamanı tutmayan kayda dokunulmamalı.
    hybrid::bg_apply_once();
    hybrid::bg_forget();
    corrupt_start();
    check(hybrid::bg_recover() == 0 && wait_state(ps, 'T') == 'T', "recover: baslangic zamani farkli kayda dokunulmadi");
    kill(ps, SIGCONT);
    check(advancing(0), "elle SIGCONT");

    // Kapanan süreç tablodan düşer.
    hybrid::bg_apply_once();
    kill(ps, SIGKILL);
    waitpid(ps, nullptr, 0);
    ps = -1;
    check(hybrid::bg_apply_once() == 0 && hybrid::bg_count(nullptr) == 0, "kapanan surec tablodan dustu");
    hybrid::bg_restore_all();

    // X11 yoksa kısıcı açılmaz; varsa başlat/durdur.
    const char* disp = std::getenv("DISPLAY");
    char saved[128] = {0};
    if (disp) std::snprintf(saved, sizeof(saved), "%s", disp);
    unsetenv("DISPLAY");
    check(hybrid::bg_start(nullptr) == -3, "DISPLAY yok: bg_start -3 (kapali)");
    if (saved[0]) setenv("DISPLAY", saved, 1);
    const int rc = hybrid::bg_start(nullptr);
    std::printf("     bg_start (DISPLAY=%s): %d\n", saved[0] ? saved : "-", rc);
    if (rc == 0) {
        usleep(600 * 1000);
        hybrid::bg_stop();
        check(hybrid::bg_count(nullptr) == 0, "X11: bg_start/bg_stop calisti");
    } else {
        check(rc == -3, "X11 yok/okunamiyor: bg_start -3");
    }
    hybrid::bg_stop();  // ikinci çağrı güvenli

    kill(pe, SIGKILL);
    waitpid(pe, nullptr, 0);
    unlink(susp);
    unlink(eco);
    unlink(g_counter);
    rmdir(g_dir);
    std::printf("%d gecti, %d hata\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
