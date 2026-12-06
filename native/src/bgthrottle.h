// bgthrottle.h — Oyun ön plandayken izin listesindeki arka plan süreçlerini kısar (EcoQoS + BELOW_NORMAL),
// isteğe bağlı listedekileri tamamen askıya alır (NtSuspendProcess). Ön plan değişince/kapanışta hepsi geri alınır.
// Güvenlik: yalnızca izin listesi (allowlist) + sabit yasak liste + Windows klasörü altındaki exe'ler reddedilir +
// yalnızca aynı oturum. Kayıt tablosu sabit boyutlu (tahsis yok). Çökme için durum dosyası: sonraki açılışta geri alınır.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hybrid {

constexpr int kBgMaxNames   = 32;
constexpr int kBgMaxEntries = 256;

// Linux (bgthrottle_linux.cpp): /proc tarama, aynı UID, ön plan X11 _NET_ACTIVE_WINDOW (libX11 dlopen).
// Yalnızca askıya alma (SIGSTOP/SIGCONT) uygulanır; eco listesi uygulanmaz (renice root'suz geri alınamaz).
// Adlardaki ".exe" soneki Linux'ta atılır: aynı config iki platformda çalışır (chrome.exe -> chrome).
#ifdef _WIN32
using bg_char = wchar_t;  // UTF-16
#else
using bg_char = char;     // UTF-8
#endif

// Listeleri ayrıştırır (virgülle ayrılmış exe adları, büyük/küçük harf duyarsız). Yasak listedekiler atlanır.
// statePath: çökme kurtarma dosyası (boş/nullptr = yok). Dönüş: uygulanacak ad sayısı (Windows: eco + suspend,
// Linux: yalnızca suspend).
int bg_configure(const bg_char* eco, const bg_char* suspend, const bg_char* statePath);

// Senkron çekirdek (thread'siz; testler ve worker kullanır). Yalnızca tek thread'den çağrılmalı.
int  bg_apply_once();   // süreçleri tarar, yeni eşleşenleri kısar. Dönüş: tablodaki toplam kayıt
void bg_restore_all();  // tüm kayıtları geri alır, durum dosyasını siler
void bg_forget();       // TEST: geri almadan tabloyu unutur (çökmeyi taklit eder)
int  bg_recover();      // durum dosyasındaki (önceki çalışmadan kalan) süreçleri geri alır. Dönüş: geri alınan
int  bg_count(int* suspended);  // tablodaki kayıt sayısı; suspended != nullptr ise askıdaki sayısı

// Ön plan izleme thread'i (250 ms yoklama). counters: ctlState + kCtlBgThrottled (2 x int32), nullptr olabilir.
// Önce bg_configure çağrılmalı. Dönüş: 0 başarı, -1 zaten çalışıyor, -2 thread/olay oluşturulamadı,
// -3 (Linux) ön plan penceresi okunamıyor (X11 yok / yalnızca Wayland): kısıcı kapalı.
int  bg_start(std::uint8_t* counters);
void bg_stop();                // thread'i durdurur, bekler, her şeyi geri alır. Birden fazla çağrı güvenli.
// Süreç çıkışı. Windows (DllMain): thread ölmüş olabilir; kilitsiz, yalnızca kernel32 çağrıları.
// Linux (destructor): diğer thread'ler hâlâ çalışır; worker durdurulup beklenir, sonra geri alınır.
void bg_emergency_restore();

} // namespace hybrid
