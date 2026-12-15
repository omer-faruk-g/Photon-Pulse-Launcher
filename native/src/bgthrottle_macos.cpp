// bgthrottle_macos.cpp — v7.0 macOS: arka plan süreç kısıcı kapalıdır.
// macOS'ta başka uygulamaları askıya almak (SIGSTOP) ya da önceliğini düşürmek kullanıcıdan Erişilebilirlik /
// Tam Disk Erişimi gibi izinler ister ve App Nap zaten görünmeyen uygulamaları kısar. Bu yüzden bütün çağrılar
// güvenli no-op'tur; bg_start -3 döner (Linux'ta "ön plan okunamıyor" ile aynı anlam: kısıcı kapalı).
#include "bgthrottle.h"

namespace hybrid {

int  bg_configure(const bg_char*, const bg_char*, const bg_char*) { return 0; }
int  bg_apply_once() { return 0; }
void bg_restore_all() {}
void bg_forget() {}
int  bg_recover() { return 0; }
int  bg_count(int* suspended) {
    if (suspended) *suspended = 0;
    return 0;
}
int  bg_start(std::uint8_t*) { return -3; }
void bg_stop() {}
void bg_emergency_restore() {}

} // namespace hybrid
