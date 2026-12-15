# macOS (v7.0.0)

PPL 7.0.0 runs natively on macOS 11 Big Sur or newer, as one Universal build for Apple Silicon (M1-M4, arm64) and Intel
(x86_64). No compiled file is stored in this repository or in GitHub Releases: get the app from the website's Live
Build (GitHub Actions `macos-latest`, 1-day artifact) or build it yourself.

## What you get

| Part | File | Notes |
| --- | --- | --- |
| Launcher | `PhotonPulseLauncher.app` (`Contents/MacOS/HybridLauncher`) | GLFW Cocoa window, Retina framebuffer, Cmd shortcuts |
| PPL Guard | `Contents/MacOS/pplg` | YARA + ClamAV if installed, `com.apple.quarantine` note |
| HybridEngine | `natives/macos/libhybridengine.dylib` inside `hybridengine-7.0.0.jar` | arm64 NEON + x86_64 AVX2 / scalar |

Folders: launcher data and `launcher.json` in `~/Library/Application Support/PhotonPulse/Launcher` (the `.app` stays
read-only), Minecraft in `~/Library/Application Support/minecraft`, PPL files in `.../minecraft/photonpulse`.

## First launch (Gatekeeper)

The app is ad-hoc signed, not notarized (notarization needs a paid Apple Developer account). On first launch macOS
says it cannot verify the developer. Open **System Settings > Privacy & Security**, scroll down and press
**Open Anyway**, then **Open**. Right-click > Open in Finder works too. Check the download first:

```
shasum -a 256 PhotonPulseLauncher-7.0.0-macos-universal.app.zip hybridengine-7.0.0.jar
```

and compare with `SHA256SUMS.txt` from the same zip.

## Limits

- OpenGL is capped at 4.1 Core on macOS. Hi-Z culling (compute + SSBO, GL 4.3) and frame generation stay off; render
  scale, CAS and the native frustum culling work. The hardware profile caps its suggestion at "High".
- Vulkan only through MoltenVK (Vulkan SDK or Homebrew `molten-vk`). It is detected, OpenGL stays the default.
- The background-process throttler is off on macOS (it would need extra privacy permissions; App Nap already slows
  hidden apps). The launcher does not replace itself on macOS: it tells you when a new version is out and opens the
  download page.
- Java: Mojang's `mac-os-arm64` / `mac-os` runtimes; if a version is missing there, Eclipse Temurin from
  `api.adoptium.net` (SHA-256 checked). On Apple Silicon the arm64 Java is always used, even if the launcher runs
  under Rosetta.

## Build from source

Needs Xcode Command Line Tools (`xcode-select --install`), CMake, Python 3 and JDK 21 (`JAVA_HOME`).

```
bash tools/fetch_third_party.sh
bash tools/build_native_macos.sh     # build/native-macos/libhybridengine.dylib (Universal, engine tests)
bash tools/build_pplg_macos.sh       # build/launcher-macos/pplg (Universal, pplg_test)
bash tools/build_launcher_macos.sh   # build/launcher-macos/PhotonPulseLauncher.app (unit tests, codesign verify)
```

The mod jar picks up `build/native-macos/libhybridengine.dylib` automatically (`gradle -p mod build`).

## What was tested where

- Cloud (Linux): all launcher, pplg, engine unit tests incl. `macos_test` (paths, arch, Mojang rules, Java platform)
  and a Zig cross-compile + link of the launcher sources, pplg and the engine for arm64 and x86_64 macOS.
- `ci-macos.yml` / Live Build: real macOS build on Apple Silicon, x86_64 slices under Rosetta 2.
- Not tested: a real Intel Mac, the game running on macOS with the engine loaded, MoltenVK.
