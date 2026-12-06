// hw.h — işletim sistemi / sürücü seviyesi ayarlar. Windows: hw.cpp, Linux: hw_linux.cpp
// (Linux'ta yalnızca kHwThreadPrio olabilir: nice -5, CAP_SYS_NICE gerekir).
#pragma once
#include <cstddef>
#include <cstdint>

namespace hybrid {

// hw_boost dönüş maskesi: hangi adımlar başarılı oldu.
constexpr int kHwPriorityClass = 1;  // süreç HIGH_PRIORITY_CLASS
constexpr int kHwThreadPrio    = 2;  // çağıran thread THREAD_PRIORITY_HIGHEST
constexpr int kHwIdealCore     = 4;  // çağıran thread'e en hızlı çekirdek ipucu (sert kilit değil)
constexpr int kHwNoThrottle    = 8;  // EcoQoS / güç kısıtlaması kapalı
constexpr int kHwTimer         = 16; // zamanlayıcı çözünürlüğü 0.5 ms (NtSetTimerResolution)
constexpr int kHwPeriod        = 32; // timeBeginPeriod(1): belgelenmiş 1 ms isteği (Nt çağrısı yoksa yedek)

// Render thread'inden bir kez çağrılır. Dönüş: yukarıdaki bitlerin OR'u.
int hw_boost();

// Süreç önceliğini ve zamanlayıcıyı geri bırakır. Birden fazla çağrı güvenli.
// Dönüş: bu çağrıda geri bırakılanların maskesi (kHwPeriod: timeEndPeriod(1) başarılı, kHwTimer, kHwPriorityClass).
int hw_restore();

// GL bağlamı olan thread'den çağrılır. GL_RENDERER metnini shared'e (HUD yerleşimi: [int32 uzunluk][UTF-8]) yazar.
// vsyncOff ise ve swap interval 0 değilse wglSwapIntervalEXT(0) ile zorlar.
// Dönüş: >=0 son swap interval; -1 GL bağlamı yok; -2 glGetString yok; -3 buffer geçersiz.
int render_probe(std::uint8_t* shared, std::size_t capacity, bool vsyncOff);

} // namespace hybrid
