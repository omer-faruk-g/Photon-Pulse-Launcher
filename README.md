# Photon Pulse Launcher (PPL)

Custom C++ Minecraft launcher and **HybridEngine**, a hybrid Java/C++ native performance engine for Minecraft 1.21.7 (Fabric).

Core version: **v1.2.6**

[English](#english) | [Türkçe](#türkçe)

---

## English

### Prebuilt release

If you do not want to set up a build environment (llvm-mingw / MinGW-w64, CMake, Gradle, JDK), a ready-to-run Launcher (`.exe`) and Mod (`.jar`) package will be available soon on **[Buy Me a Coffee](https://buymeacoffee.com/ohe1017fgb)**.

This repository contains source code only. No prebuilt binaries are published here or in GitHub Releases.

### Architecture

| Component | Language | Description |
|-----------|----------|-------------|
| `launcher/` | C++ (Win32 / Linux, GLFW + Dear ImGui) | Native launcher: settings UI, modpack install and sync, game start |
| `mod/` | Java (Fabric, Mixin) | HybridEngine Fabric mod for Minecraft 1.21.7 |
| `native/` | C++ (JNI) + LuaJIT | Native engine (`engine.dll` / `libengine.so`): frame statistics, AVX2 culling, background process control, Lua controller |
| `bundled_modpack/` | config | Configuration and manifest of the bundled performance modpack |
| `tools/` | PowerShell / Bash | Build and install scripts |

### Features

- **Render scale** from 10% to 100% (world only; the GUI always renders at 100%)
- **CAS sharpening** (port of AMD FidelityFX Contrast Adaptive Sharpening, MIT)
- **Frame generation** (x2 / x3 presented frames)
- **Display refresh / 60 Hz present limit**: the game loop runs uncapped while buffer swaps happen only at the display refresh rate
- **Game Mode**: throttles or suspends selected background processes while playing
- **Star rendering toggle** (disable stars)
- **Ultra Benchmark mode** (sky-only scene, skips terrain updates and non-player ticking)
- **Multi-version support via ViaFabricPlus**: connect to servers from 1.8.x to 1.21.7
- **Offline login** (offline UUID)
- Windows and Linux builds for the launcher and the native engine

### Benchmark results

Tested on a GTX 1660 Ti Mobile laptop:

| Scenario | FPS |
|----------|-----|
| Baseline | 380 |
| Normal world / flat world | 1,531 |
| Ultra Benchmark mode | 1,889 |

Results depend on hardware, resolution and settings.

### Building from source

Requirements:

- Windows: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (clang, MinGW-w64), CMake, `mingw32-make`
- Linux: `g++`, `cmake`, `make`, X11 development headers (`libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev`)
- JDK 25+ to run Gradle 9.8.2 (the mod itself targets Java 21)
- [Gradle 9.8.2](https://gradle.org/releases/) (the Gradle wrapper JAR is not included in this repository)

Third-party sources go into `third_party/` (not tracked):

```
git clone https://github.com/LuaJIT/LuaJIT third_party/LuaJIT
git clone --branch 3.4 https://github.com/glfw/glfw third_party/glfw
git clone --branch v1.91.9 https://github.com/ocornut/imgui third_party/imgui
git clone https://github.com/nothings/stb third_party/stb
```

Restore the Gradle wrapper once:

```
cd mod
gradle wrapper --gradle-version 9.8.2
```

Build (Windows, PowerShell):

```
tools\build_luajit.ps1
tools\build_native.ps1
tools\build_launcher.ps1
tools\build_mod.ps1
```

Build (Linux):

```
bash tools/build_native_linux.sh
bash tools/build_launcher.sh
```

The mod JAR is written to `mod/build/libs/`.

### License

Copyright (C) 2026 Photon Pulse

This project is licensed under the **GNU Affero General Public License v3.0** (`AGPL-3.0`). See [LICENSE](LICENSE).

If you modify this software, or run a modified version for users over a network, you must make the complete corresponding source code available under the same license.

Third-party components keep their own licenses: LuaJIT (MIT), GLFW (zlib), Dear ImGui (MIT), stb (MIT / public domain), AMD FidelityFX CAS algorithm (MIT). Mods in the bundled modpack are not part of this repository and belong to their respective authors.

Minecraft is a trademark of Mojang Studios. This project is not affiliated with or endorsed by Mojang Studios or Microsoft.

---

## Türkçe

### Hazır derlenmiş sürüm

Derleme ortamı (llvm-mingw / MinGW-w64, CMake, Gradle, JDK) kurmakla uğraşmak istemeyenler için tek tıkla çalışan hazır Launcher (`.exe`) ve Mod (`.jar`) paketi çok yakında **[Buy Me a Coffee](https://buymeacoffee.com/ohe1017fgb)** sayfasında yayınlanacaktır.

Bu repoda yalnızca kaynak kodu bulunur. Hazır derlenmiş dosyalar ne burada ne de GitHub Releases'te yayınlanır.

### Mimari

| Bileşen | Dil | Açıklama |
|---------|-----|----------|
| `launcher/` | C++ (Win32 / Linux, GLFW + Dear ImGui) | Native launcher: ayar arayüzü, modpack kurulumu ve eşitleme, oyunu başlatma |
| `mod/` | Java (Fabric, Mixin) | Minecraft 1.21.7 için HybridEngine Fabric modu |
| `native/` | C++ (JNI) + LuaJIT | Native motor (`engine.dll` / `libengine.so`): kare istatistikleri, AVX2 budama, arka plan süreç kontrolü, Lua denetleyici |
| `bundled_modpack/` | config | Paketle gelen performans modpack'inin ayarları ve manifesti |
| `tools/` | PowerShell / Bash | Derleme ve kurulum betikleri |

### Özellikler

- **Render ölçeği** %10 ile %100 arası (yalnızca dünya; arayüz her zaman %100)
- **CAS keskinleştirme** (AMD FidelityFX Contrast Adaptive Sharpening portu, MIT)
- **Kare üretimi** (Frame Generation, x2 / x3 sunulan kare)
- **Ekran Hz / 60 Hz sunum sınırı**: oyun döngüsü sınırsız çalışır, ekrana kare yalnızca ekran yenileme hızında gönderilir
- **Oyun Modu**: oynarken seçili arka plan süreçlerini kısar veya dondurur
- **Yıldız çizimini kapatma**
- **Ultra Benchmark modu** (yalnızca gökyüzü sahnesi; arazi güncellemesi ve oyuncu dışı tick atlanır)
- **ViaFabricPlus ile çoklu sürüm desteği**: 1.8.x ile 1.21.7 arası sunuculara bağlanma
- **Çevrimdışı giriş** (offline UUID)
- Launcher ve native motor için Windows ve Linux derlemeleri

### Benchmark sonuçları

GTX 1660 Ti Mobile dizüstü bilgisayarda test edilmiştir:

| Senaryo | FPS |
|---------|-----|
| Başlangıç | 380 |
| Normal dünya / düz dünya | 1.531 |
| Ultra Benchmark modu | 1.889 |

Sonuçlar donanıma, çözünürlüğe ve ayarlara göre değişir.

### Kaynaktan derleme

Gereksinimler, üçüncü parti kaynaklar ve derleme komutları için yukarıdaki İngilizce [Building from source](#building-from-source) bölümüne bakın.

### Lisans

Bu proje **GNU Affero General Public License v3.0** (`AGPL-3.0`) ile lisanslanmıştır. Ayrıntılar için [LICENSE](LICENSE) dosyasına bakın.

Bu yazılımı değiştiren ya da değiştirilmiş bir sürümünü ağ üzerinden kullanıcılara sunan herkes, kaynak kodunun tamamını aynı lisansla açık tutmak zorundadır.

Üçüncü parti bileşenler kendi lisanslarını korur. Paketteki modlar bu repoya dahil değildir ve kendi geliştiricilerine aittir.

Minecraft, Mojang Studios'un ticari markasıdır. Bu proje Mojang Studios veya Microsoft ile bağlantılı değildir ve onlar tarafından onaylanmamıştır.
