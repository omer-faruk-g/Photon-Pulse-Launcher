# PPL v6.0.0 Mobil (Android ARM64) / Mobile (Android ARM64)

## Türkçe

v6.0.0 ile PPL'nin kendi Android uygulaması var: **Photon Pulse Launcher (Android)**, ayrı depo
[omer-faruk-g/PPL-Android](https://github.com/omer-faruk-g/PPL-Android) (Zalith Launcher 2 tabanlı, GPL-3.0, resmi olmayan
değiştirilmiş sürüm). Uygulama `hybridengine-6.0.0.jar`'ı içinde taşır ve yeni kategorilerde kendiliğinden açar;
Katalog Pazarı'ndan paket kurar. APK GitHub'da yayınlanmaz, kaynaktan derlenir (PPL-Android `tools/build_apk.sh`).

Eski yol da çalışır:

1. **HybridEngine evrensel jar'ı** (`hybridengine-6.0.0.jar`) Android ARM64 motorunu (`natives/android-arm64/libengine.so`) içinde taşır. Zalith Launcher ya da PojavLauncher'da oyun açılınca mod Android'i algılar ve bu motoru yükler.
2. **Launcher'da ".mrpack Dışa Aktar"** düğmesi seçili kategoriyi tek dosya yapar: `<.minecraft>/photonpulse/exports/<kategori>-<tarih>.mrpack`.
3. Dosyayı telefonda **modpack içe aktar** ile aç.

### Telefonda neler çalışır

| Özellik | Android |
| --- | --- |
| HUD (FPS, CPS, Ping) | Evet |
| Kısa komut tuşları (/hub, /spawn, /lobby) | Evet (fiziksel klavye ya da ekran tuşu eşlemesi) |
| Mod FPS Analizi ve F9 kart verisi | Evet (kart PNG'si masaüstü launcher'da çizilir) |
| LuaJIT LOD denetleyicisi, NEON culling çekirdeği | Evet |
| Render ölçeği, CAS | Yalnız Vulkan (26.4) ya da Zink çizicisinde; güvenli modda kapalı (MobileGate) |
| Kare üretimi, Hi-Z | Hayır: ham OpenGL 3.3/4.2 ister, mobil GL katmanları bunları güvenle sağlamaz |
| Arka plan süreç kısıcı | Hayır: Android başka uygulamaları durdurmaya izin vermez |

### Derleme (geliştirici)

- `mobile/build_android.sh`: Android NDK r26+ ile `build/native-android/libengine.so` üretir. Sonra `tools/build_mod.ps1` (ya da `gradlew build`) bu dosyayı jar'a gömer. Dosya yoksa jar mobilde motorsuz çalışır, oyun yine açılır.
- `mobile/test_arm64.sh`: NDK ve telefon olmadan, `aarch64-linux-gnu` çapraz derleyici ve `qemu-user` ile NEON culling'i skaler yolla karşılaştırır. LuaJIT ARM64 kontrolcüsünü ve JNI sembollerini de sınar.
- GitHub Actions (`.github/workflows/android.yml`) ikisini de her push'ta çalıştırır. Derlenen dosyalar yüklenmez (GitHub'da ikili dosya yok kuralı).

## English

Since v6.0.0 PPL has its own Android app: **Photon Pulse Launcher (Android)** in the separate repository
[omer-faruk-g/PPL-Android](https://github.com/omer-faruk-g/PPL-Android) (based on Zalith Launcher 2, GPL-3.0, unofficial
modified version). It embeds `hybridengine-6.0.0.jar`, turns it on in new categories and installs Catalog packs. The APK is
not published on GitHub; build it from source (PPL-Android `tools/build_apk.sh`).

The old route still works: the universal jar carries the ARM64 engine, and ".mrpack Export" in the desktop launcher
creates a pack you can import in Zalith or PojavLauncher.

### What works on the phone

| Feature | Android |
| --- | --- |
| HUD (FPS, CPS, Ping) | Yes |
| Quick command keys (/hub, /spawn, /lobby) | Yes (physical keyboard or on-screen key mapping) |
| Mod FPS Analysis and F9 card data | Yes (the PNG card is drawn by the desktop launcher) |
| LuaJIT LOD controller, NEON culling core | Yes |
| Render scale, CAS | Only on Vulkan (26.4) or the Zink renderer; off in safe mode (MobileGate) |
| Frame generation, Hi-Z | No: they need raw OpenGL 3.3/4.2, which mobile GL layers don't provide safely |
| Background process throttler | No: Android does not allow pausing other apps |

### Building (developers)

- `mobile/build_android.sh` builds `build/native-android/libengine.so` with Android NDK r26+. Then `tools/build_mod.ps1` (or `gradlew build`) embeds it in the jar. Without the file, the jar still runs on mobile, just without the engine.
- `mobile/test_arm64.sh` needs no NDK or phone. It uses an `aarch64-linux-gnu` cross compiler and `qemu-user` to compare NEON culling against the scalar path, and also tests the LuaJIT ARM64 controller and the JNI symbols.
- GitHub Actions (`.github/workflows/android.yml`) runs both on every push. Build outputs are never uploaded (no binaries on GitHub).
