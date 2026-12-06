// controller.h — LuaJIT LOD kontrolcüsü: SPSC halkadan kare sürelerini tüketir, LOD seviyesini yayınlar.
// Thread modeli: Java render thread'i ÜRETİCİ; native worker thread TÜKETİCİ ve lua_State'in tek kullanıcısı.
//
// Durum buffer'ı (64 bayt hizalı, en az kControllerStateBytes):
//   [0]  int32  lod     : worker release ile yazar, Java getAcquire ile okur
//   [8]  double ema_ms  : lod'dan önce yazılır (yalnızca gösterim için)
//   [16] int32  frames  : tüketilen kayıt sayısı (test/teşhis)
//   [20] int32  error   : 0 = çalışıyor, <0 = Lua hatası (kontrolcü durdu)
//   Kare istatistikleri (frame_stats.h, her 2 s'lik pencere sonunda; seqlock ile korunur):
//   [24] float p50_ms  [28] float p99_ms  [32] float max_ms  [36] float avg_fps
//   [40] int32 stat_seq : yazarken tek, bitince çift; 0 = henüz pencere yok. Okuyucu seq/alanlar/seq okur.
//   [44] int32 pressure : 0-3 ani kare süresi artışı (controller.lua, hızlı/yavaş EMA oranı); release ile yazılır
//   [48] float low1_ms  : en yavaş %1 karelerin ortalaması (seqlock içinde, p50..fps ile birlikte)
//   [52] int32 bg_throttled, [56] int32 bg_suspended : bgthrottle thread'i yazar (yalnızca gösterim)
#pragma once
#include <cstddef>
#include <cstdint>

namespace hybrid {

constexpr std::size_t kCtlLod = 0;
constexpr std::size_t kCtlEma = 8;
constexpr std::size_t kCtlFrames = 16;
constexpr std::size_t kCtlError = 20;
constexpr std::size_t kCtlP50 = 24;
constexpr std::size_t kCtlP99 = 28;
constexpr std::size_t kCtlMax = 32;
constexpr std::size_t kCtlFps = 36;
constexpr std::size_t kCtlStatSeq = 40;
constexpr std::size_t kCtlPressure = 44;
constexpr std::size_t kCtlLow1 = 48;
constexpr std::size_t kCtlBgThrottled = 52;
constexpr std::size_t kCtlBgSuspended = 56;
constexpr std::size_t kControllerStateBytes = 64;

constexpr std::int32_t kRecFrameMs = 1;  // halka kayıt tipi: kare süresi (controller.lua ile aynı)
constexpr double kStatsWindowMs = 2000.0;

// controller.lua'yı yükler ve buffer'ları bağlar (thread başlatmaz). lua_boot'tan sonra çağrılmalı.
// Dönüş: 0 başarı; -1 Lua yok; -2 halka geçersiz; -3 durum buffer'ı geçersiz; -4 script hatası; -5 zaten çalışıyor.
int controller_attach(std::uint8_t* ring, std::size_t ringBytes, std::uint8_t* state, std::size_t stateBytes);

// Yayınlanmış tüm kayıtları Lua'ya verir, sonucu durum buffer'ına yazar. Dönüş: kayıt sayısı, <0 hata.
// Worker çalışırken dışarıdan çağrılmamalı (tek tüketici kuralı).
int controller_drain_once();

// Worker thread'ini başlatır (attach'ten sonra). Dönüş: 0 başarı, <0 hata.
int controller_run();

// Worker'ı durdurur ve bekler; Lua referansını bırakır. Birden fazla çağrı güvenli.
void controller_stop();

} // namespace hybrid
