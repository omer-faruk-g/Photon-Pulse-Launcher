// benchwatch.cpp — bkz. benchwatch.h
#include "benchwatch.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include "benchcard.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <sys/event.h>
#include <unistd.h>
#else
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

namespace hl {

std::vector<BenchEvent> bench_process(const fs::path& gameDir, const std::string& accent) {
    std::vector<BenchEvent> out;
    for (const fs::path& f : bench_new_files(gameDir, "")) {
        const fs::path card = bench_card_path(gameDir, f);
        std::error_code ec;
        const fs::path failed = card.parent_path() / (U(card.filename()) + ".hata.txt");
        if (fs::exists(card, ec) || fs::exists(failed, ec)) continue;
        BenchEvent e;
        std::string text;
        BenchResult r;
        if (!read_text(f, text) || !bench_parse(text, r, e.err)) {
            e.err = "Benchmark dosyası okunamadı: " + U(f) + (e.err.empty() ? "" : " (" + e.err + ")");
            fs::create_directories(card.parent_path(), ec);
            write_text(failed, e.err + "\n");  // aynı dosya her bildirimde yeniden raporlanmasın
            out.push_back(e);
            continue;
        }
        if (r.cpu.empty()) r.cpu = cpu_name();
        bench_compare(gameDir, f, r);  // v7.1: hibrit hatta OpenGL'e göre kazanç
        if (!bench_card_png(r, accent, card, e.err)) {
            out.push_back(e);
            continue;
        }
        e.card = card;
        char b[160];
        std::snprintf(b, sizeof(b), "%.0f FPS ortalama, %.0f zirve", r.avgFps, r.peakFps);
        e.summary = b;
        if (!r.pipeline.empty()) e.summary += ", " + r.pipeline;
        if (r.hasGain) {
            std::snprintf(b, sizeof(b), " (OpenGL'e göre %+.0f%%)", r.gainPct);
            e.summary += b;
        }
        if (!r.mods.empty()) {
            std::snprintf(b, sizeof(b), ", en çok: %s %.2f ms", r.mods[0].name.c_str(), r.mods[0].ms);
            e.summary += b;
        }
        out.push_back(e);
    }
    return out;
}

struct BenchWatch::Impl {
    std::mutex              m;
    std::vector<BenchEvent> events;
    std::atomic<bool>       stop{false}, running{false};
#ifdef _WIN32
    HANDLE stopEv = nullptr;
    ~Impl() {
        if (stopEv) CloseHandle(stopEv);
    }
#else
    int stopPipe[2] = {-1, -1};
    ~Impl() {  // iki taraf da (arayüz ve thread) bıraktığında: yazma, kapanmış/yeniden kullanılmış tanıtıcıya gitmez
        if (stopPipe[0] >= 0) close(stopPipe[0]);
        if (stopPipe[1] >= 0) close(stopPipe[1]);
    }
#endif
};

BenchWatch::BenchWatch() = default;
BenchWatch::~BenchWatch() { stop(); }

bool BenchWatch::active() const { return impl_ && impl_->running.load(); }

void BenchWatch::stop() {
    if (!impl_) return;
    impl_->stop = true;
#ifdef _WIN32
    if (impl_->stopEv) SetEvent(impl_->stopEv);
#else
    if (impl_->stopPipe[1] >= 0) {
        const char c = 1;
        (void)!write(impl_->stopPipe[1], &c, 1);
    }
#endif
    impl_.reset();  // thread kendi kopyasıyla kapanır
}

std::vector<BenchEvent> BenchWatch::poll() {
    std::vector<BenchEvent> out;
    if (!impl_) return out;
    std::lock_guard<std::mutex> l(impl_->m);
    out.swap(impl_->events);
    return out;
}

void BenchWatch::start(const fs::path& gameDir, const std::string& accent, void (*wake)()) {
    stop();
    auto st = std::make_shared<Impl>();
    const fs::path dir = gameDir / "hybridengine" / "bench";
    std::error_code ec;
    fs::create_directories(dir, ec);
#ifdef _WIN32
    st->stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE ch = FindFirstChangeNotificationW(dir.wstring().c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (!st->stopEv || ch == INVALID_HANDLE_VALUE) return;
#elif defined(__APPLE__)
    // v7.0 macOS: kqueue ile klasör değişimi (EVFILT_VNODE NOTE_WRITE) + durdurma borusu. Olay yokken thread uyur.
    if (pipe(st->stopPipe) != 0) return;
    const int dfd = open(dir.c_str(), O_EVTONLY);
    const int ifd = dfd >= 0 ? kqueue() : -1;
    if (ifd < 0) {
        if (dfd >= 0) close(dfd);
        return;
    }
    struct kevent ch[2];
    EV_SET(&ch[0], dfd, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND, 0, nullptr);
    EV_SET(&ch[1], st->stopPipe[0], EVFILT_READ, EV_ADD, 0, 0, nullptr);
    if (kevent(ifd, ch, 2, nullptr, 0, nullptr) < 0) {
        close(ifd), close(dfd);
        return;
    }
#else
    if (pipe(st->stopPipe) != 0) return;
    const int ifd = inotify_init1(IN_CLOEXEC);
    if (ifd < 0 || inotify_add_watch(ifd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO) < 0) {
        if (ifd >= 0) close(ifd);
        return;
    }
#endif
    st->running = true;
    impl_ = st;
    std::thread([st, gameDir, accent, wake
#ifdef _WIN32
                 , ch
#elif defined(__APPLE__)
                 , ifd, dfd
#else
                 , ifd
#endif
    ] {
        for (;;) {
#ifdef _WIN32
            HANDLE hs[2] = {ch, st->stopEv};
            const DWORD w = WaitForMultipleObjects(2, hs, FALSE, INFINITE);
            if (w != WAIT_OBJECT_0 || st->stop) break;
            FindNextChangeNotification(ch);
#elif defined(__APPLE__)
            struct kevent got {};
            if (kevent(ifd, nullptr, 0, &got, 1, nullptr) < 0 || st->stop) break;
            if (got.filter == EVFILT_READ) break;  // durdurma borusu
#else
            pollfd fds[2] = {{ifd, POLLIN, 0}, {st->stopPipe[0], POLLIN, 0}};
            if (::poll(fds, 2, -1) < 0 || (fds[1].revents & POLLIN) || st->stop) break;
            char buf[4096];
            (void)!read(ifd, buf, sizeof(buf));
#endif
            std::this_thread::sleep_for(std::chrono::milliseconds(250));  // mod dosyayı bitirsin
            if (st->stop) break;
            auto ev = bench_process(gameDir, accent);
            if (ev.empty()) continue;
            {
                std::lock_guard<std::mutex> l(st->m);
                for (auto& e : ev) st->events.push_back(std::move(e));
            }
            if (wake) wake();
        }
#ifdef _WIN32
        FindCloseChangeNotification(ch);
#elif defined(__APPLE__)
        close(ifd), close(dfd);
#else
        close(ifd);
#endif
        st->running = false;
    }).detach();
}

} // namespace hl
