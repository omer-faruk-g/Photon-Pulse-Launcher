// cull_mt.h — v6.3 çok çekirdekli frustum culling: büyük section listelerini (>= kCullMtMin kutu) 64'lük
// bloklara bölüp küçük bir iş havuzunda paralel işler. Sonuç bit bit cull_best() ile aynıdır (aynı çekirdek
// fonksiyonu, yalnızca aralıklar bölünür). İşçiler ilk büyük çağrıda açılır ve iş yokken koşul değişkeninde
// uyur (boşta CPU harcamaz). Küçük listelerde ya da tek çekirdekte doğrudan tek iş parçacığı yolu kullanılır.
#pragma once
#include "cull.h"

namespace hybrid {

constexpr std::uint32_t kCullMtMin   = 4096;  // bunun altında iş parçacığı uyandırmak kazandırmıyor
constexpr std::uint32_t kCullMtChunk = 2048;  // 64'ün katı: SoA hizası (256 B) ve maske baytı korunur

// fn ile aynı sözleşme. workers = 0 → otomatik (çekirdek - 1, en fazla 4).
void cull_mt(CullFn fn, const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
             std::uint8_t* outMask, unsigned workers = 0);

unsigned cull_mt_workers();  // açık işçi sayısı (0 = henüz açılmadı)
void     cull_mt_shutdown(); // DLL kapanışı ve testler için

} // namespace hybrid
