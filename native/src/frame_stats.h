// frame_stats.h — Kare süresi istatistikleri: p50, p99, max, ortalama FPS, 1% low (en yavaş %1'in ortalaması).
// Worker thread'inde (tek kullanıcı) çalışır; sabit diziler, tahsis yok, Lua'ya dokunmaz.
// Histogram logaritmik: her kova bir öncekinden %3 geniş (0.05 ms .. ~91 ms, üstü son kovada).
// Bu yüzden yüzdelikler ~%1.5 hassasiyetle bulunur; max ve FPS ham değerlerden tam hesaplanır.
// Pencere SÜRE tabanlı (kare sürelerinin toplamı): FPS'ten bağımsız, saat çağrısı yok.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace hybrid {

struct FrameStatsOut {
    float p50_ms;
    float p99_ms;
    float max_ms;
    float avg_fps;
    float low1_ms;  // en yavaş %1 karelerin ortalama süresi; 1% low FPS = 1000 / low1_ms
};

class FrameStats {
public:
    static constexpr int    kBuckets = 256;
    static constexpr double kMinMs   = 0.05;
    static constexpr double kRatio   = 1.03;

    explicit FrameStats(double windowMs = 2000.0) : window_ms_(windowMs) { reset(); }

    void reset() {
        std::memset(counts_, 0, sizeof(counts_));
        std::memset(sums_, 0, sizeof(sums_));
        n_ = 0;
        sum_ = 0.0;
        min_ = 0.0;
        max_ = 0.0;
    }

    // Bir kare ekler. Pencere dolduysa out'u doldurur, sıfırlar ve true döner.
    // Negatif/NaN değerler yok sayılır; büyük değerler kırpılmaz (max gerçek takılmayı göstersin).
    bool add(double ms, FrameStatsOut& out) {
        if (!(ms >= 0.0)) return false;
        const int b = bucket(ms);
        ++counts_[b];
        sums_[b] += ms;
        if (n_ == 0 || ms < min_) min_ = ms;
        if (ms > max_) max_ = ms;
        ++n_;
        sum_ += ms;
        if (sum_ < window_ms_) return false;

        out.p50_ms  = static_cast<float>(percentile(0.50));
        out.p99_ms  = static_cast<float>(percentile(0.99));
        out.max_ms  = static_cast<float>(max_);
        out.avg_fps = static_cast<float>(sum_ > 0.0 ? n_ * 1000.0 / sum_ : 0.0);
        out.low1_ms = static_cast<float>(slowest_mean(0.01));
        reset();
        return true;
    }

private:
    static int bucket(double ms) {
        if (ms <= kMinMs) return 0;
        // Kova i (i >= 1): [kMinMs * r^(i-1), kMinMs * r^i)
        const int i = static_cast<int>(std::log(ms / kMinMs) / std::log(kRatio)) + 1;
        return i < kBuckets ? i : kBuckets - 1;
    }

    // q yüzdeliği: sıralı kümede ceil(q*n). eleman. Kova ortası (geometrik) gözlenen [min, max]'a sıkıştırılır:
    // tüm kareler aynıysa sonuç tam değerdir, son kova (> ~91 ms) max'ı aşmaz.
    double percentile(double q) const {
        std::uint32_t rank = static_cast<std::uint32_t>(std::ceil(q * n_));
        if (rank == 0) rank = 1;
        std::uint32_t cum = 0;
        int i = 0;
        for (; i < kBuckets; ++i) {
            cum += counts_[i];
            if (cum >= rank) break;
        }
        double v = (i == 0) ? kMinMs * 0.5 : kMinMs * std::pow(kRatio, i - 0.5);
        if (v < min_) v = min_;
        if (v > max_) v = max_;
        return v;
    }

    // En yavaş ceil(q*n) karenin ortalaması: üst kovadan aşağı iner, kısmi kovada kova ortalaması kullanılır.
    // Kova içindeki gerçek toplamlar tutulduğu için tam dolu kovalarda sonuç kesindir.
    double slowest_mean(double q) const {
        std::uint32_t k = static_cast<std::uint32_t>(std::ceil(q * n_));
        if (k == 0) k = 1;
        std::uint32_t taken = 0;
        double acc = 0.0;
        for (int i = kBuckets - 1; i >= 0 && taken < k; --i) {
            const std::uint32_t c = counts_[i];
            if (c == 0) continue;
            const std::uint32_t use = (k - taken < c) ? k - taken : c;
            acc += (use == c) ? sums_[i] : sums_[i] * use / c;
            taken += use;
        }
        return taken ? acc / taken : 0.0;
    }

    std::uint32_t counts_[kBuckets];
    double        sums_[kBuckets];
    std::uint32_t n_;
    double        sum_;
    double        min_;
    double        max_;
    double        window_ms_;
};

} // namespace hybrid
