// cull_mt.cpp — bkz. cull_mt.h. Kilit yalnızca iş dağıtımında alınır; bloklar atomik sayaçla paylaştırılır.
#include "cull_mt.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace hybrid {
namespace {

struct Job {
    CullFn fn = nullptr;
    const Frustum* f = nullptr;
    const float* const* soa = nullptr;
    std::uint32_t count = 0;
    std::uint8_t* mask = nullptr;
    std::uint32_t chunks = 0;
};

class Pool {
public:
    void ensure(unsigned n) {
        if (!threads_.empty() || n == 0) return;
        quit_ = false;
        for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this] { loop(); });
    }

    unsigned size() const { return static_cast<unsigned>(threads_.size()); }

    void stop() {
        {
            std::lock_guard<std::mutex> lk(m_);
            quit_ = true;
        }
        cv_.notify_all();
        for (auto& t : threads_) t.join();
        threads_.clear();
    }

    void run(const Job& job) {
        std::lock_guard<std::mutex> serial(callMu_);  // aynı anda tek iş (oyun tek render thread'inden çağırır)
        {
            std::unique_lock<std::mutex> lk(m_);
            // v6.4: önceki işin geç uyanan işçisi hâlâ eski işin kopyasıyla dolaşıyorsa sayaçlar sıfırlanmadan önce
            // çıkmasını bekle; yoksa yeni işin blok numarasını eski (serbest kalmış olabilecek) tamponlara yazabilirdi.
            idleCv_.wait(lk, [&] { return active_ == 0; });
            job_ = job;
            next_.store(0, std::memory_order_relaxed);
            done_.store(0, std::memory_order_relaxed);
            ++gen_;
        }
        cv_.notify_all();
        work(job);  // çağıran iş parçacığı da çalışır
        std::unique_lock<std::mutex> lk(m_);
        // Tüm bloklar bitti VE işe katılan her işçi çıktı: dönüşten sonra tamponlara kimse dokunmaz.
        doneCv_.wait(lk, [&] { return done_.load(std::memory_order_acquire) >= job.chunks && active_ == 0; });
    }

private:
    // j: işin kilit altında alınmış kopyası (paylaşılan job_ kilitsiz okunmaz).
    void work(const Job& j) {
        for (;;) {
            const std::uint32_t c = next_.fetch_add(1, std::memory_order_relaxed);
            if (c >= j.chunks) break;
            const std::uint32_t begin = c * kCullMtChunk;
            const std::uint32_t n = std::min(kCullMtChunk, j.count - begin);
            const float* const sub[kAxisCount] = {j.soa[0] + begin, j.soa[1] + begin, j.soa[2] + begin,
                                                  j.soa[3] + begin, j.soa[4] + begin, j.soa[5] + begin};
            j.fn(*j.f, sub, n, j.mask + begin / 8);
            if (done_.fetch_add(1, std::memory_order_acq_rel) + 1 == j.chunks) {
                std::lock_guard<std::mutex> lk(m_);
                doneCv_.notify_all();
            }
        }
    }

    void loop() {
        std::uint64_t seen = 0;
        for (;;) {
            Job j;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [&] { return quit_ || gen_ != seen; });
                if (quit_) return;
                seen = gen_;
                j = job_;   // kopya kilit altında: yarım yazılmış iş görülmez
                ++active_;  // run() bu işçi çıkmadan dönmez ve yeni iş başlatmaz
            }
            work(j);
            {
                std::lock_guard<std::mutex> lk(m_);
                --active_;
            }
            doneCv_.notify_all();
            idleCv_.notify_all();
        }
    }

    std::mutex callMu_, m_;
    std::condition_variable cv_, doneCv_, idleCv_;
    std::vector<std::thread> threads_;
    Job job_;
    std::atomic<std::uint32_t> next_{0}, done_{0};
    std::uint64_t gen_ = 0;
    unsigned active_ = 0;  // m_ altında: şu an work() içindeki işçi sayısı
    bool quit_ = false;
};

// Bilerek sızdırılır: süreç kapanırken (Windows DLL_PROCESS_DETACH) iş parçacığı join etmek kilitlenebilir.
Pool& pool() {
    static Pool* p = new Pool;
    return *p;
}

unsigned auto_workers() {
    const unsigned hc = std::thread::hardware_concurrency();
    return hc <= 1 ? 0u : std::min(hc - 1, 4u);
}

} // namespace

void cull_mt(CullFn fn, const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
             std::uint8_t* outMask, unsigned workers) {
    const unsigned want = workers ? workers : auto_workers();
    if (count < kCullMtMin || want == 0) {
        fn(f, soa, count, outMask);
        return;
    }
    Pool& p = pool();
    p.ensure(want);
    Job j;
    j.fn = fn;
    j.f = &f;
    j.soa = soa;
    j.count = count;
    j.mask = outMask;
    j.chunks = (count + kCullMtChunk - 1) / kCullMtChunk;
    p.run(j);
}

unsigned cull_mt_workers() { return pool().size(); }

void cull_mt_shutdown() { pool().stop(); }

} // namespace hybrid
