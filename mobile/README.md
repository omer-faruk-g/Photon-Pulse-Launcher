# PPL v5.0.0 Mobil (Android ARM64) / Mobile (Android ARM64)

## Türkçe

PPL telefonda ayrı bir uygulama (APK) olarak gelmez. Bunun yerine:

1. **HybridEngine evrensel jar'ı** (`hybridengine-5.0.0.jar`) Android ARM64 motorunu (`natives/android-arm64/libengine.so`) içinde taşır. Zalith Launcher ya da PojavLauncher'da oyun açılınca mod Android'i algılar ve bu motoru yükler.
2. **Launcher'da ".mrpack Dışa Aktar"** düğmesi (Ana Ekran'daki kategori çubuğu, indirme simgesi ya da kategoriye sağ tık) seçili kategoriyi tek dosya yapar: `<.minecraft>/photonpulse/exports/<kategori>-<tarih>.mrpack`.
3. Dosyayı telefona at ve Zalith ya da PojavLauncher'da **modpack içe aktar** ile aç. Modrinth'te kayıtlı modlar telefonda Modrinth'ten iner. Diğerleri (HybridEngine dahil) paketin içindedir. Ayarlar, HUD kutuları ve kısa komutlar da paketle gelir.

### Telefonda neler çalışır

| Özellik | Android |
| --- | --- |
| HUD (FPS, CPS, Ping) | Evet |
| Kısa komut tuşları (/hub, /spawn, /lobby) | Evet (fiziksel klavye ya da ekran tuşu eşlemesi) |
| Mod FPS Analizi ve F9 kart verisi | Evet (kart PNG'si masaüstü launcher'da çizilir) |
| LuaJIT LOD denetleyicisi, NEON culling çekirdeği | Evet |
| Render ölçeği, CAS, kare üretimi, Hi-Z | Hayır: ham OpenGL 3.3/4.2 ister, mobil GL katmanları (GL4ES, Zink, ANGLE) bunları güvenle sağlamaz |
| Arka plan süreç kısıcı | Hayır: Android başka uygulamaları durdurmaya izin vermez |

### Derleme (geliştirici)

- `mobile/build_android.sh`: Android NDK r26+ ile `build/native-android/libengine.so` üretir. Sonra `tools/build_mod.ps1` (ya da `gradlew build`) bu dosyayı jar'a gömer. Dosya yoksa jar mobilde motorsuz çalışır, oyun yine açılır.
- `mobile/test_arm64.sh`: NDK ve telefon olmadan, `aarch64-linux-gnu` çapraz derleyici ve `qemu-user` ile NEON culling'i skaler yolla karşılaştırır. LuaJIT ARM64 kontrolcüsünü ve JNI sembollerini de sınar.
- GitHub Actions (`.github/workflows/android.yml`) ikisini de her push'ta çalıştırır. Derlenen dosyalar yüklenmez (GitHub'da ikili dosya yok kuralı).

## English

PPL does not ship its own Android app (APK). Instead:

1. The **universal HybridEngine jar** (`hybridengine-5.0.0.jar`) carries the Android ARM64 engine (`natives/android-arm64/libengine.so`). In Zalith Launcher or PojavLauncher, the mod detects Android and loads it.
2. The launcher's **".mrpack Export"** button (download icon on the Home category bar, or right-click a category) turns the selected category into one file: `<.minecraft>/photonpulse/exports/<category>-<date>.mrpack`.
3. Copy it to the phone and open it with **import modpack** in Zalith or PojavLauncher. Mods that are on Modrinth download from Modrinth. Everything else (HybridEngine included) is inside the pack, together with configs, HUD boxes and quick commands.

### What works on the phone

| Feature | Android |
| --- | --- |
| HUD (FPS, CPS, Ping) | Yes |
| Quick command keys (/hub, /spawn, /lobby) | Yes (physical keyboard or on-screen key mapping) |
| Mod FPS Analysis and F9 card data | Yes (the PNG card is drawn by the desktop launcher) |
| LuaJIT LOD controller, NEON culling core | Yes |
| Render scale, CAS, frame generation, Hi-Z | No: they need raw OpenGL 3.3/4.2, which mobile GL layers (GL4ES, Zink, ANGLE) don't provide safely |
| Background process throttler | No: Android does not allow pausing other apps |

### Building (developers)

- `mobile/build_android.sh` builds `build/native-android/libengine.so` with Android NDK r26+. Then `tools/build_mod.ps1` (or `gradlew build`) embeds it in the jar. Without the file, the jar still runs on mobile, just without the engine.
- `mobile/test_arm64.sh` needs no NDK or phone. It uses an `aarch64-linux-gnu` cross compiler and `qemu-user` to compare NEON culling against the scalar path, and also tests the LuaJIT ARM64 controller and the JNI symbols.
- GitHub Actions (`.github/workflows/android.yml`) runs both on every push. Build outputs are never uploaded (no binaries on GitHub).
