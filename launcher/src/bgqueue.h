// bgqueue.h — v3.4 sıralı arka plan kuyruğu (arkadaş sunucusu çağrıları). Tek iş parçacığı, işler sırayla çalışır;
// sonuç geri çağrıları arayüz iş parçacığında poll() içinde çalışır. Kuyruk boşken iş parçacığı uyur (CPU 0).
// App::job'dan ayrıdır: indirme/kurulum sürerken arkadaş listesi ve LAN duyuruları da işlenebilsin.
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace hl {

class BgQueue {
public:
    using Done = std::function<void()>;
    // fn arka planda çalışır ve arayüzde çalışacak geri çağrıyı döner (boş olabilir).
    using Task = std::function<Done()>;

    ~BgQueue() {
        {
            std::lock_guard<std::mutex> l(m_);
            stop_ = true;
            tasks_.clear();
        }
        cv_.notify_all();
        if (th_.joinable()) th_.join();
    }
    void post(Task t) {
        {
            std::lock_guard<std::mutex> l(m_);
            if (!th_.joinable()) th_ = std::thread([this] { loop(); });
            tasks_.push_back(std::move(t));
            ++pending_;
        }
        cv_.notify_one();
    }
    // Arayüz iş parçacığı: biten işlerin geri çağrılarını çalıştırır.
    void poll() {
        std::deque<Done> done;
        {
            std::lock_guard<std::mutex> l(m_);
            done.swap(done_);
        }
        for (auto& d : done)
            if (d) d();
    }
    bool busy() const {
        std::lock_guard<std::mutex> l(m_);
        return pending_ > 0;
    }

private:
    void loop() {
        for (;;) {
            Task t;
            {
                std::unique_lock<std::mutex> l(m_);
                cv_.wait(l, [this] { return stop_ || !tasks_.empty(); });
                if (stop_) return;
                t = std::move(tasks_.front());
                tasks_.pop_front();
            }
            Done d = t();
            std::lock_guard<std::mutex> l(m_);
            done_.push_back(std::move(d));
            --pending_;
        }
    }
    mutable std::mutex      m_;
    std::condition_variable cv_;
    std::deque<Task>        tasks_;
    std::deque<Done>        done_;
    std::thread             th_;
    int                     pending_ = 0;
    bool                    stop_ = false;
};

} // namespace hl
