// job.h — launcher'da tek seferlik arka plan işi (indirme, çeviri, giriş). Yalnızca kullanıcı bir işlem başlatınca
// açılır ve iş bitince kapanır; oyun sürecine hiçbir iş parçacığı girmez. Arayüz her karede poll() ile durumu okur.
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hl {

class Job {
public:
    ~Job() {
        cancel = true;
        if (th_.joinable()) th_.join();
    }
    bool busy() const { return running_.load(); }
    // fn arka planda çalışır; dönüşü onDone'a (arayüz iş parçacığında, poll içinde) verilir.
    bool start(const std::string& title, std::function<bool(Job&)> fn, std::function<void(bool)> onDone = {}) {
        if (running_) return false;
        if (th_.joinable()) th_.join();
        cancel = false;
        done = 0, total = 0;
        {
            std::lock_guard<std::mutex> l(m_);
            title_ = title, stage_.clear();
        }
        onDone_ = std::move(onDone);
        finished_ = false;
        running_ = true;
        th_ = std::thread([this, fn = std::move(fn)] {
            ok_ = fn(*this);
            running_ = false;
            finished_ = true;
        });
        return true;
    }
    // Arayüz iş parçacığı: biriken günlük satırlarını alır; iş bittiyse onDone'u bir kez çağırır.
    void poll(const std::function<void(const std::string&)>& logFn) {
        std::vector<std::string> lines;
        {
            std::lock_guard<std::mutex> l(m_);
            lines.swap(log_);
        }
        for (const auto& s : lines) logFn(s);
        if (finished_.exchange(false)) {
            if (th_.joinable()) th_.join();
            // Geri çağrı yeni bir iş başlatabilir (start onDone_'ı değiştirir): önce yerele taşınır.
            auto cb = std::move(onDone_);
            onDone_ = nullptr;
            if (cb) cb(ok_);
        }
    }
    void log(const std::string& s) {
        std::lock_guard<std::mutex> l(m_);
        log_.push_back(s);
    }
    void stage(const std::string& s) {
        std::lock_guard<std::mutex> l(m_);
        stage_ = s;
    }
    std::string title() const {
        std::lock_guard<std::mutex> l(m_);
        return title_;
    }
    std::string stage_text() const {
        std::lock_guard<std::mutex> l(m_);
        return stage_;
    }
    float fraction() const {
        const int t = total.load();
        return t > 0 ? static_cast<float>(done.load()) / static_cast<float>(t) : 0.f;
    }

    std::atomic<bool> cancel{false};
    std::atomic<int>  done{0}, total{0};

private:
    std::thread              th_;
    mutable std::mutex       m_;
    std::string              title_, stage_;
    std::vector<std::string> log_;
    std::function<void(bool)> onDone_;
    std::atomic<bool>        running_{false}, finished_{false};
    bool                     ok_ = false;
};

} // namespace hl
