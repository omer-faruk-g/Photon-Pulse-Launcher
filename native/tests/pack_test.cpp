// pack_test — v7.1 yüz paketleri: kodla/çöz gidiş-dönüş, alan sınırları, UV yönleri, köşe geometrisi, negatif
// doğrulama. Java FacePacker aynı vektörleri CoreTest'te kullanır (altın değerler burada sabit).
#include <cstdio>
#include <cstdlib>
#include <random>

#include "vkt/pack.h"

using namespace hybrid::vkt;

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c);    \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

static bool same(const Face& a, const Face& b) {
    if (a.x != b.x || a.y != b.y || a.z != b.z || a.dir != b.dir || a.sprite != b.sprite || a.orient != b.orient ||
        a.material != b.material || a.tint != b.tint)
        return false;
    for (int k = 0; k < 4; ++k)
        if (a.ao[k] != b.ao[k] || a.block[k] != b.block[k] || a.sky[k] != b.sky[k]) return false;
    return true;
}

int main() {
    std::printf("[1] altin degerler (Java FacePacker ile ayni)\n");
    {
        Face f{};
        f.x = 15, f.y = 0, f.z = 7, f.dir = 5, f.sprite = 12345, f.orient = 6, f.material = 3, f.tint = 200;
        for (int k = 0; k < 4; ++k) f.ao[k] = k, f.block[k] = 160, f.sky[k] = 240;
        const std::uint64_t w = encode_compact(f);
        std::printf("  compact = 0x%016llx\n", static_cast<unsigned long long>(w));
        CHECK(w == 0x688FAC87981CD70FULL);
        CHECK(same(decode_compact(w), f));
        f.block[2] = 33, f.sky[3] = 7;
        std::uint64_t wd[2];
        encode_wide(f, wd);
        std::printf("  wide    = 0x%016llx 0x%016llx\n", static_cast<unsigned long long>(wd[0]),
                    static_cast<unsigned long long>(wd[1]));
        CHECK(wd[0] == 0x00688C87981CD70FULL);
        CHECK(wd[1] == 0x07A0F021F0A0F0A0ULL);
        CHECK(same(decode_wide(wd), f));
    }
    std::printf("[2] rastgele gidis-donus (200k)\n");
    {
        std::mt19937_64 rng(71);
        int bad = 0;
        for (int i = 0; i < 200000; ++i) {
            Face f{};
            f.x = rng() & 15, f.y = rng() & 15, f.z = rng() & 15, f.dir = rng() % 6, f.sprite = rng() % kMaxSprites;
            f.orient = rng() & 7, f.material = rng() & 7, f.tint = rng() & 255;
            const int bl = (rng() & 15) << 4, sk = (rng() & 15) << 4;
            for (int k = 0; k < 4; ++k) f.ao[k] = rng() % 5, f.block[k] = bl, f.sky[k] = sk;
            const std::uint64_t w = encode_compact(f);
            if (!same(decode_compact(w), f) || !valid_compact(w, 256, kMaxSprites)) ++bad;
            for (int k = 0; k < 4; ++k) f.block[k] = rng() & 255, f.sky[k] = rng() & 255;
            std::uint64_t wd[2];
            encode_wide(f, wd);
            if (!same(decode_wide(wd), f) || !valid_wide(wd, 256, kMaxSprites) || dir_of(wd[0]) != f.dir) ++bad;
        }
        CHECK(bad == 0);
    }
    std::printf("[3] UV yonleri: 8 yon farkli ve her biri birim karenin 4 kosesi\n");
    {
        int seen[8] = {};
        for (int o = 0; o < 8; ++o) {
            int mask = 0, sig = 0;
            for (int k = 0; k < 4; ++k) {
                int a, b;
                orient_uv(o, k, a, b);
                mask |= 1 << (a * 2 + b);
                sig = sig * 4 + a * 2 + b;
            }
            CHECK(mask == 15);
            seen[o] = sig;
        }
        for (int i = 0; i < 8; ++i)
            for (int j = i + 1; j < 8; ++j) CHECK(seen[i] != seen[j]);
        int a, b;
        orient_uv(0, 2, a, b);
        CHECK(a == 1 && b == 1);
    }
    std::printf("[4] kose geometrisi: U x V disa bakar\n");
    {
        const int normal[6][3] = {{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
        for (int d = 0; d < 6; ++d) {
            const auto& ax = kDirAxes[d];
            const int c[3] = {ax.u[1] * ax.v[2] - ax.u[2] * ax.v[1], ax.u[2] * ax.v[0] - ax.u[0] * ax.v[2],
                              ax.u[0] * ax.v[1] - ax.u[1] * ax.v[0]};
            CHECK(c[0] == normal[d][0] && c[1] == normal[d][1] && c[2] == normal[d][2]);
            // yüz düzlemi küpün doğru tarafında
            const int axis = normal[d][0] ? 0 : normal[d][1] ? 1 : 2;
            const int want = (normal[d][axis] > 0) ? 1 : 0;
            CHECK(ax.base[axis] == want);
        }
    }
    std::printf("[5] negatif dogrulama\n");
    {
        Face f{};
        f.dir = 2, f.sprite = 10, f.tint = 3;
        std::uint64_t w = encode_compact(f);
        CHECK(valid_compact(w, 4, 11));
        CHECK(!valid_compact(w, 3, 11));   // palet dışı
        CHECK(!valid_compact(w, 4, 10));   // sprite dışı
        CHECK(!valid_compact(w | (6ULL << 12), 4, 11));          // yön 6
        CHECK(!valid_compact(w | (5ULL << 52), 4, 11));          // AO 5
        std::uint64_t wd[2];
        encode_wide(f, wd);
        CHECK(valid_wide(wd, 4, 11));
        wd[0] |= 1ULL << 60;
        CHECK(!valid_wide(wd, 4, 11));     // üst bitler dolu
        wd[0] = (encode_compact(f) & ((1ULL << 44) - 1)) | (7ULL << 44);
        CHECK(!valid_wide(wd, 4, 11));     // AO 7
    }
    std::printf(g_fail ? "pack_test: %d HATA\n" : "pack_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}
