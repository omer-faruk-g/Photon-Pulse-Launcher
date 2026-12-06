// controller_test.cpp — LOD kontrolcüsü (Minecraft'sız):
//  1) Senkron senaryolar (süre tabanlı): histerezis, kademe kademe düşüş/toparlanma, render mesafesi kademeleri,
//     tek takılmaya bağışıklık, VSync denemesi, hedef değişimi, 0.28 ms agresif hedef.
//  2) Worker thread: ayrı üretici thread kare süresi yazar, worker tüketip LOD yayınlar; kayıp kayıt olmamalı.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "controller.h"
#include "frame_stats.h"
#include "lua_bridge.h"
#include "ring.h"

namespace {

constexpr std::size_t kCap = 1024;
alignas(64) std::uint8_t g_ringMem[hybrid::kRingData + kCap * sizeof(hybrid::RingRecord)];
alignas(64) std::uint8_t g_state[hybrid::kControllerStateBytes];
alignas(64) std::uint8_t g_shared[256];
int g_fail = 0;

std::int32_t lod() { return __atomic_load_n(reinterpret_cast<std::int32_t*>(g_state + hybrid::kCtlLod), __ATOMIC_ACQUIRE); }
std::int32_t pressure() { return __atomic_load_n(reinterpret_cast<std::int32_t*>(g_state + hybrid::kCtlPressure), __ATOMIC_ACQUIRE); }
std::int32_t frames() { return __atomic_load_n(reinterpret_cast<std::int32_t*>(g_state + hybrid::kCtlFrames), __ATOMIC_ACQUIRE); }
double ema() { double d; std::memcpy(&d, g_state + hybrid::kCtlEma, sizeof(d)); return d; }

void check(bool ok, const char* what) {
    std::printf("[controller_test] %-58s %s (lod=%d ema=%.2f)\n", what, ok ? "OK" : "HATA", lod(), ema());
    if (!ok) ++g_fail;
}

// count kare boyunca ms süreli kare besler; her 64 kayıtta bir tüketir (halka taşmasın).
// Dönüş: LOD'un ilk değiştiği kare indeksi (değişmezse -1).
int feed(double ms, int count, int type = 1) {
    hybrid::SpscRing r(g_ringMem, sizeof(g_ringMem));
    const std::int32_t start = lod();
    int changedAt = -1;
    for (int i = 0; i < count; ++i) {
        r.push({type, 0, ms});
        if (hybrid::controller_drain_once() < 0) { std::printf("drain hatasi\n"); std::exit(1); }
        if (changedAt < 0 && lod() != start) changedAt = i;
    }
    return changedAt;
}

float stat(std::size_t off) { float f; std::memcpy(&f, g_state + off, sizeof(f)); return f; }
std::int32_t statSeq() { return __atomic_load_n(reinterpret_cast<std::int32_t*>(g_state + hybrid::kCtlStatSeq), __ATOMIC_ACQUIRE); }

bool near(double a, double b, double rel) { return a >= b * (1 - rel) && a <= b * (1 + rel); }

void statsCheck(bool ok, const char* what, const hybrid::FrameStatsOut& s) {
    std::printf("[controller_test] %-58s %s (p50=%.3f p99=%.3f max=%.3f fps=%.1f)\n", what, ok ? "OK" : "HATA",
                s.p50_ms, s.p99_ms, s.max_ms, s.avg_fps);
    if (!ok) ++g_fail;
}

// FrameStats birim testleri (Lua'sız).
void frameStatsTests() {
    hybrid::FrameStatsOut s{};
    {   // Hep 3 ms: 667. kare 2001 ms ile pencereyi kapatır.
        hybrid::FrameStats fs(2000.0);
        int closedAt = -1;
        for (int i = 0; i < 700 && closedAt < 0; ++i) if (fs.add(3.0, s)) closedAt = i;
        statsCheck(closedAt == 666 && s.p50_ms == 3.0f && s.p99_ms == 3.0f && s.max_ms == 3.0f &&
                   near(s.avg_fps, 333.33, 0.001), "stats: sabit 3 ms -> p50=p99=max=3, ~333 FPS", s);
    }
    {   // 98 x 3 ms + 2 x 40 ms = 374 ms: p99 (99. kare) 40 ms kovasında, max tam 40.
        hybrid::FrameStats fs(374.0);
        bool closed = false;
        for (int i = 0; i < 98; ++i) closed |= fs.add(3.0, s);
        bool c1 = fs.add(40.0, s);
        bool c2 = fs.add(40.0, s);
        statsCheck(!closed && !c1 && c2 && near(s.p50_ms, 3.0, 0.02) && near(s.p99_ms, 40.0, 0.03) && s.max_ms == 40.0f &&
                   near(s.avg_fps, 267.38, 0.001) && s.low1_ms == 40.0f, "stats: 98x3 + 2x40 ms -> p99~40, max=40, low1=40", s);
    }
    {   // 1000 kare: 985x2 + 10x10 + 5x30 ms. En yavaş %1 (10 kare) = 5x30 + 5x10 -> ortalama tam 20 ms.
        hybrid::FrameStats fs(2220.0);
        bool c = false;
        for (int i = 0; i < 985; ++i) c |= fs.add(2.0, s);
        for (int i = 0; i < 10; ++i) c |= fs.add(10.0, s);
        for (int i = 0; i < 5; ++i) c |= fs.add(30.0, s);
        statsCheck(c && near(s.low1_ms, 20.0, 0.0001) && near(s.p99_ms, 10.0, 0.03),
                   "stats: 1% low = en yavas 10 karenin ortalamasi (20 ms)", s);
    }
    {   // Çok büyük kare son kovaya düşer, max kırpılmaz; yüzdelik max'ı aşmaz.
        hybrid::FrameStats fs(100.0);
        bool c = fs.add(150.0, s);
        statsCheck(c && s.max_ms == 150.0f && s.p99_ms <= 150.0f && s.p99_ms > 90.0f,
                   "stats: 150 ms tek kare -> max=150, p99 <= max", s);
    }
    {   // Geçersiz değerler yok sayılır; pencere dolmadan yayın yok.
        hybrid::FrameStats fs(2000.0);
        bool c = fs.add(-1.0, s);
        c = fs.add(std::nan(""), s) || c;
        c = fs.add(5.0, s) || c;
        statsCheck(!c, "stats: negatif/NaN yok sayilir, dolmayan pencere yayinlanmaz", s);
    }
}

} // namespace

int main() {
    frameStatsTests();
    if (hybrid::lua_boot(g_shared, sizeof(g_shared)) != 0) { std::printf("lua_boot basarisiz\n"); return 1; }
    int rc = hybrid::controller_attach(g_ringMem, sizeof(g_ringMem), g_state, sizeof(g_state));
    if (rc != 0) { std::printf("attach hata %d\n", rc); return 1; }

    // Hedef 60 FPS = 16.67 ms; düşüş eşiği 19.17 ms, toparlanma eşiği 14.17 ms, karşılama 17.5 ms.
    // Pencereler süre tabanlı: düşüş 100 ms (RD kademelerine 5 s), toparlanma 2 s (RD'den 10 s), deneme 5 s.
    feed(10.0, 300);
    check(lod() == 0, "hizli kareler (10 ms): LOD 0");

    // Tek seferlik 5 s takılma 50 ms'ye kırpılır; tek kare 100 ms'lik düşüş penceresini dolduramaz.
    feed(5000.0, 1);
    feed(10.0, 50);
    check(lod() == 0, "tek takilma (5000 ms) LOD'u degistirmez");

    // Histerezis bandı: 18 ms hedefin üstünde ama düşüş eşiğinin altında -> değişmez.
    feed(18.0, 500);
    check(lod() == 0, "histerezis bandi (18 ms, 500 kare): LOD sabit");

    // Yavaş kareler: EMA ilk 30 ms karede eşiği geçer; 4 kare = 120 ms >= 100 ms -> 4. karede LOD 1.
    int at = feed(30.0, 4);
    check(lod() == 1 && at == 3, "yavas kareler (30 ms): ~100 ms'de LOD 1");
    feed(30.0, 8);
    check(lod() == 3, "8 kare (240 ms) daha: LOD 3");
    feed(30.0, 150);
    check(lod() == 3, "RD kademesi icin 4.5 s yetmez: LOD 3");
    feed(30.0, 20);
    check(lod() == 4, "5 s yavaslik: LOD 4 (render mesafesi -2)");
    feed(30.0, 170);
    check(lod() == 5, "5 s daha: LOD 5");
    feed(30.0, 300);
    check(lod() == 5, "uzun yavaslik: LOD 5'te doyar");

    // Bant içinde (18 ms) toparlanma ve deneme yok.
    feed(18.0, 500);
    check(lod() == 5, "bantta (18 ms) toparlanma yok: LOD 5 sabit");

    // Hızlı kareler: RD kademelerinden çıkış 10 s (8 ms x 1250), sonra her 2 s'de (250 kare) bir kademe.
    at = feed(8.0, 1300);
    check(lod() == 4 && at >= 1250 && at <= 1265, "hizli kareler (8 ms): ~10 s sonra LOD 4");
    feed(8.0, 1300);
    check(lod() == 3, "10 s daha: LOD 3");
    feed(8.0, 800);
    check(lod() == 0, "her 2 s'de bir kademe: LOD 0");

    // VSync: kareler 16.7 ms'ye kilitli, EMA %85 eşiğine hiç inmez. Deneme yoluyla toparlanmalı.
    constexpr double kVsync = 1000.0 / 60.0;
    feed(10.0, 400);                    // son denemenin penceresi kapansın (bekleme 5 s'ye döner)
    feed(30.0, 20);
    check(lod() == 3, "vsync oncesi: 30 ms kareler LOD 3");
    at = feed(kVsync, 400);
    // EMA ~30'dan %105 (17.5 ms) altına ~17 karede iner; +5 s (300 kare) bekleme.
    check(lod() == 2 && at >= 300 && at <= 340, "vsync (16.7 ms): ~5 s sonra deneme, LOD 2");
    feed(kVsync, 600);
    check(lod() == 0, "vsync: her ~5 s'de bir kademe, LOD 0");
    feed(kVsync, 200);                  // deneme penceresi kapansın

    // Başarısız deneme: deneme sonrası 3 s içinde yeniden yavaşlarsa bekleme 10 s'ye çıkar.
    feed(30.0, 5);                      // LOD 1
    check(lod() == 1, "deneme oncesi: LOD 1");
    feed(kVsync, 400);                  // deneme -> LOD 0 (deneme penceresi hâlâ açık)
    check(lod() == 0, "deneme: LOD 0'a donuldu");
    feed(30.0, 5);                      // pencere içinde düşüş -> LOD 1, bekleme 10 s
    check(lod() == 1, "deneme basarisiz: LOD 1");
    feed(kVsync, 400);
    check(lod() == 1, "geri cekilme: 400 karede (6.7 s) yeni deneme yok");
    feed(kVsync, 300);
    check(lod() == 0, "geri cekilme: ~10 s'de yeni deneme, LOD 0");

    // Hedef değişimi: 30 FPS hedefinde (33.3 ms) 30 ms kareler artık yavaş değil.
    feed(1000.0 / 30.0, 1, 2);
    feed(30.0, 300);
    check(lod() == 0, "hedef 30 FPS: 30 ms kareler LOD 0");

    // Agresif hedef 0.28 ms (3500 FPS): 3 ms kareler hep yavaş. 34 kare (102 ms) -> LOD 1,
    // ~300 ms'de LOD 3, sonra 5'er s ile LOD 5; hedef hiç karşılanmadığı için geri dönüş/deneme yok.
    feed(0.28, 1, 2);
    at = feed(3.0, 40);
    check(lod() == 1 && at == 33, "hedef 0.28 ms: ~100 ms'de LOD 1");
    feed(3.0, 4000);
    check(lod() == 5, "hedef 0.28 ms: 12 s sonra LOD 5");
    feed(3.0, 20000);
    check(lod() == 5, "hedef 0.28 ms: 60 s boyunca LOD 5'te kalir (deneme yok)");
    feed(1000.0 / 60.0, 1, 2);          // hedefi geri al
    feed(8.0, 4000);
    check(lod() == 0, "hedef 60 FPS'e donunce 8 ms karelerle LOD 0");

    // Durum buffer'ında istatistik: son pencereler 8 ms kare -> p50=8, ~125 FPS; seq çift ve > 0.
    {
        const std::int32_t q = statSeq();
        hybrid::FrameStatsOut s{stat(hybrid::kCtlP50), stat(hybrid::kCtlP99), stat(hybrid::kCtlMax), stat(hybrid::kCtlFps), stat(hybrid::kCtlLow1)};
        statsCheck(q > 0 && (q & 1) == 0 && s.p50_ms == 8.0f && s.max_ms == 8.0f && s.low1_ms == 8.0f && near(s.avg_fps, 125.0, 0.001),
                   "state: seq cift, p50=8 ms, ~125 FPS yayinlandi", s);
        feed(8.0, 250);  // 2000 ms = bir pencere daha
        statsCheck(statSeq() == q + 2, "state: 2 s'lik pencere -> seq +2", s);
    }

    // Baskı sinyali (hedeften bağımsız): sabit kareler -> 0; ani 30 ms -> hızlı/yavaş EMA oranı ~2.6 -> 3;
    // toparlanınca her kademe için 1 s tutma. Yüksek FPS'te <1 ms titreme baskı sayılmaz.
    feed(8.0, 500);
    check(pressure() == 0, "baski: sabit 8 ms -> 0");
    feed(30.0, 10);
    check(pressure() == 3, "baski: 300 ms boyunca 30 ms kare -> 3");
    feed(8.0, 50);
    check(pressure() >= 2, "baski: 400 ms sonra tutma suresi dolmadi -> hala >= 2");
    feed(8.0, 1000);
    check(pressure() == 0, "baski: 8 s toparlanma -> 0");
    for (int i = 0; i < 400; ++i) feed((i & 1) ? 3.5 : 3.0, 1);
    check(pressure() == 0, "baski: 3.0/3.5 ms titreme (fark < 1 ms) -> 0");
    feed(1000.0 / 60.0, 1, 2);
    feed(8.0, 300);

    // --- Worker thread: ayrı üretici, gerçek zamanlı ---
    const std::int32_t before = frames();
    rc = hybrid::controller_run();
    if (rc != 0) { std::printf("run hata %d\n", rc); return 1; }
    constexpr int kFrames = 400;
    std::thread producer([] {
        hybrid::SpscRing r(g_ringMem, sizeof(g_ringMem));
        for (int i = 0; i < kFrames; ) {
            if (r.push({1, i, 40.0})) ++i;  // 25 FPS: hedefin çok altında
            else std::this_thread::yield();
            if ((i & 63) == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    producer.join();
    for (int w = 0; w < 200 && frames() - before < kFrames; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    hybrid::controller_stop();
    check(frames() - before == kFrames, "worker: 400 kaydin hepsi tuketildi (kayip yok)");
    check(lod() == 5, "worker: 40 ms kareler (16 s) -> LOD 5 yayinlandi");

    hybrid::lua_shutdown();
    std::printf("[controller_test] %s\n", g_fail ? "BASARISIZ" : "BASARILI");
    return g_fail ? 1 : 0;
}
