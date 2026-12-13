// ring.h — tek üretici / tek tüketici (SPSC) kilitsiz halka tampon.
// Bellek Java'nın 64 bayt hizalı direct ByteBuffer'ıdır (NativeBridge.allocateAligned); C++ kopya almaz.
//
// Yerleşim (bayt):
//   [0..63]    head : uint32, yalnızca ÜRETİCİ yazar (release), tüketici okur (acquire)
//   [64..127]  tail : uint32, yalnızca TÜKETİCİ yazar (release), üretici okur (acquire)
//   [128..]    kayıtlar: kapasite (2'nin kuvveti) x 16 bayt
// head ve tail ayrı cache line'larda: iki çekirdek birbirinin satırını geçersiz kılmaz (false sharing yok).
// İndeksler serbest akan uint32; yuva = indeks & (kapasite-1); dolu = head - tail == kapasite.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hybrid {

constexpr std::size_t kRingHead = 0;
constexpr std::size_t kRingTail = 64;
constexpr std::size_t kRingData = 128;

// Java tarafı (SpscRing.java) aynı ofsetleri kullanır: type@0, a@4, value@8.
struct RingRecord {
    std::int32_t type;
    std::int32_t a;
    double value;
};
static_assert(sizeof(RingRecord) == 16, "Java ile ayni kayit boyu");

class SpscRing {
public:
    // Kapasite buffer boyutundan çıkar; geçersizse mask_ == 0 kalır (valid() false).
    SpscRing(std::uint8_t* base, std::size_t bytes) : base_(base) {
        if (!base || (reinterpret_cast<std::uintptr_t>(base) & 63) != 0 || bytes <= kRingData) return;
        const std::size_t cap = (bytes - kRingData) / sizeof(RingRecord);
        if (cap < 2 || (cap & (cap - 1)) != 0 || cap > (1u << 30)) return;
        mask_ = static_cast<std::uint32_t>(cap - 1);
    }

    bool valid() const { return mask_ != 0; }
    std::uint32_t capacity() const { return mask_ + 1; }

    // Üretici: dolu ise false. Kayıt önce yazılır, sonra head release ile yayınlanır.
    bool push(const RingRecord& r) {
        const std::uint32_t h = __atomic_load_n(head(), __ATOMIC_RELAXED);  // head'in sahibi biziz
        if (h - __atomic_load_n(tail(), __ATOMIC_ACQUIRE) == capacity()) return false;
        slots()[h & mask_] = r;
        __atomic_store_n(head(), h + 1, __ATOMIC_RELEASE);
        return true;
    }

    // Tüketici: o an yayınlanmış tüm kayıtları f'ye verir, tail'i tek seferde ilerletir.
    // v6.2: head bozuk yazılmışsa (head - tail > kapasite) en çok kapasite kadar kayıt okunur: 4 milyarlık döngü yok.
    template <class F>
    std::uint32_t drain(F&& f) {
        std::uint32_t t = __atomic_load_n(tail(), __ATOMIC_RELAXED);  // tail'in sahibi biziz
        const std::uint32_t h = __atomic_load_n(head(), __ATOMIC_ACQUIRE);
        if (h - t > capacity()) t = h - capacity();
        for (std::uint32_t i = t; i != h; ++i) f(slots()[i & mask_]);
        __atomic_store_n(tail(), h, __ATOMIC_RELEASE);  // yuvalar artık üreticiye serbest
        return h - t;
    }

private:
    std::uint32_t* head() const { return reinterpret_cast<std::uint32_t*>(base_ + kRingHead); }
    std::uint32_t* tail() const { return reinterpret_cast<std::uint32_t*>(base_ + kRingTail); }
    RingRecord* slots() const { return reinterpret_cast<RingRecord*>(base_ + kRingData); }

    std::uint8_t* base_;
    std::uint32_t mask_ = 0;
};

} // namespace hybrid
