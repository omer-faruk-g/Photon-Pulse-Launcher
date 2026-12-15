// arena_test — v7.1 buddy havuzu: rastgele tahsis/bırakma + tutarlılık, birleşme, çift bırakma, dolu havuz,
// parçalanma (uzun oturum benzetimi) ve kare başına hız.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

#include "vkt/arena.h"

using namespace hybrid::vkt;

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c);    \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

int main() {
    std::printf("[1] temel\n");
    {
        BuddyArena a(1000);  // 512'ye yuvarlanır
        CHECK(a.capacity() == 512);
        CHECK(a.alloc(0) == kNoBlock);
        CHECK(a.alloc(513) == kNoBlock);
        const std::uint32_t x = a.alloc(3), y = a.alloc(4), z = a.alloc(1);
        CHECK(x != kNoBlock && y != kNoBlock && z != kNoBlock);
        CHECK(a.block_units(x) == 4 && a.block_units(z) == 1);
        CHECK(x % 4 == 0 && y % 4 == 0);
        CHECK(a.used() == 9);
        CHECK(a.free(x) && !a.free(x));    // çift bırakma reddedilir
        CHECK(!a.free(x + 1));             // blok başı olmayan ofset
        CHECK(!a.free(100000));
        CHECK(a.free(y) && a.free(z));
        CHECK(a.used() == 0 && a.largest_free() == 512 && a.check());
        CHECK(a.alloc(512) == 0);
        CHECK(a.alloc(1) == kNoBlock);     // dolu
        CHECK(a.free(0) && a.check());
    }
    std::printf("[2] rastgele 400k islem + tutarlilik\n");
    {
        BuddyArena a(1U << 16);
        std::mt19937 rng(7);
        std::vector<std::uint32_t> live;
        std::uint64_t want = 0;
        int fails = 0;
        for (int i = 0; i < 400000; ++i) {
            if (live.empty() || (rng() % 100) < 52) {
                const std::uint32_t n = 1 + (rng() % 300);
                const std::uint32_t o = a.alloc(n);
                if (o == kNoBlock) { ++fails; continue; }
                live.push_back(o);
                std::uint32_t r = 1;
                while (r < n) r <<= 1;
                want += r;
            } else {
                const std::size_t j = rng() % live.size();
                want -= a.block_units(live[j]);
                CHECK(a.free(live[j]));
                live[j] = live.back();
                live.pop_back();
            }
            if ((i & 16383) == 0 && !a.check()) { CHECK(false); break; }
        }
        CHECK(a.used() == want);
        CHECK(a.check());
        for (std::uint32_t o : live) a.free(o);
        CHECK(a.used() == 0 && a.largest_free() == a.capacity() && a.check());
        std::printf("  dolu oldugu icin reddedilen: %d\n", fails);
    }
    std::printf("[3] uzun oturum: bosalinca tamamen birlesir\n");
    {
        BuddyArena a(1U << 14);
        std::mt19937 rng(3);
        for (int round = 0; round < 50; ++round) {
            std::vector<std::uint32_t> v;
            for (;;) {
                const std::uint32_t o = a.alloc(1 + rng() % 64);
                if (o == kNoBlock) break;
                v.push_back(o);
            }
            std::shuffle(v.begin(), v.end(), rng);
            for (std::uint32_t o : v) a.free(o);
            if (a.largest_free() != a.capacity()) { CHECK(false); break; }
        }
        CHECK(a.check());
    }
    std::printf("[4] hiz\n");
    {
        BuddyArena a(1U << 20);
        std::vector<std::uint32_t> v(100000);
        const auto t0 = std::chrono::steady_clock::now();
        for (int r = 0; r < 5; ++r) {
            for (auto& o : v) o = a.alloc(1 + (&o - v.data()) % 40);
            for (auto o : v) a.free(o);
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() /
                          (5.0 * 2 * v.size());
        std::printf("  %.0f ns/islem\n", ns);
        CHECK(ns < 2000);
    }
    std::printf(g_fail ? "arena_test: %d HATA\n" : "arena_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}
