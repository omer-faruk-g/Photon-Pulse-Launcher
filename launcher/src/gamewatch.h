// gamewatch.h — v3.3: başlatılan oyun süreçlerinin bitişini bekler (çökme doktoru için çıkış kodu).
// Her oyun için ayrı, ayrık (detached) bir thread wait_process'te bloklanır: WaitForSingleObject / waitpid, yani oyun
// sürerken hiç CPU kullanmaz ve oyun sürecine hiçbir şey enjekte etmez. Arayüz poll() ile biten süreçleri alır.
// Launcher oyun açıkken kapanırsa thread süreçle birlikte biter; o durumda sonraki açılışta rapor yine aranır
// (crash_check_previous).
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"

namespace hl {

struct GameExit {
    long        pid = 0;
    int         exitCode = 0;
    bool        waited = false;  // false: çıkış kodu alınamadı
    std::string gameDir;
    long long   startAt = 0;     // Unix saniyesi
    long long   outOffset = 0;   // game_output.log'un başlatma anındaki boyutu
};

class GameWatch {
public:
    void start(ProcHandle h, const GameExit& info) {
        auto st = state_;
        GameExit g = info;
        ++st->running;
        std::thread([st, h, g, wake = wake]() mutable {
            g.waited = wait_process(h, g.exitCode);
            std::lock_guard<std::mutex> l(st->m);
            st->done.push_back(g);
            --st->running;
            if (wake) wake();  // arayüz döngüsü olay beklerken uyansın (ör. glfwPostEmptyEvent; thread-safe olmalı)
        }).detach();
    }
    std::function<void()> wake;  // isteğe bağlı: süreç bitince bekçi thread'inden çağrılır
    int running() const { return state_->running.load(); }  // izlenen, hâlâ açık oyun sayısı
    std::vector<GameExit> poll() {
        std::vector<GameExit> out;
        std::lock_guard<std::mutex> l(state_->m);
        out.swap(state_->done);
        return out;
    }

private:
    struct State {
        std::mutex            m;
        std::atomic<int>      running{0};
        std::vector<GameExit> done;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

} // namespace hl
