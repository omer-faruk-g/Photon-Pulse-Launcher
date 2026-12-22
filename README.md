# Photon Pulse Launcher (PPL)

Custom C++ Minecraft launcher and **HybridEngine**, a hybrid Java/C++ native performance engine for Minecraft (Fabric): one universal jar for 1.21.4, 1.21.7-1.21.8, 1.21.11 and 26.4, on Windows, Linux, macOS (Apple Silicon + Intel, Universal) and Android ARM64.

Core version: **v7.8.0** (PPL Relay: share a LAN world over the internet without port forwarding using an invite code; mob instancing and multi-core entity preparation for crowded scenes; optional dynamic resolution; 7.7.0: world handoff between PC and phone over Wi-Fi with a QR code, see [docs/dunya-devri.md](docs/dunya-devri.md); "FPS on your GPU" estimates in the Catalog Market from shared community results; Mod Hunter finds the mod that crashes the game by automatic bisection; Fair-Play cheat stamp recognises renamed cheat mods by content and bans on match; 7.6.0: Spotify Connect in the Music Center: full Spotify control from the launcher and in game with your own free Spotify app ID, see [docs/spotify-connect.md](docs/spotify-connect.md); 7.5.0: temporal upscale, chest instancing, BC7 texture streaming for large packs, item pile limit and distant mob LOD; 7.4.0: Forge/NeoForge, modpack import (.mrpack, CurseForge, Prism) and migration, resource pack / shader / data pack store with CurseForge, one-click Microsoft sign-in, 9 new HUD modules with a drag-and-drop editor, Discord status, gallery and world manager, hand-reviewed English + community translation ([docs/translating.md](docs/translating.md)); 7.0.0: native macOS support, see [docs/macos.md](docs/macos.md); automatic updates since 6.5.0, see [docs/updater.md](docs/updater.md); earlier: v6.3 PPL Guard, LAN Fair-Play, Pro Client UI + v6.4 security hardening; see [docs/pplg.md](docs/pplg.md). Security hardening: [docs/security.md](docs/security.md))

[English](#english) | [Türkçe](#türkçe)

---

## English

### Prebuilt release

[![Modrinth: coming soon](https://img.shields.io/badge/Modrinth-coming%20soon-1bd96a?logo=modrinth&logoColor=white)](https://modrinth.com/mod/MODRINTH_SLUG)

The ready-to-use HybridEngine mod (`.jar`) will be published on **[Modrinth](https://modrinth.com/mod/MODRINTH_SLUG)** soon. Until then, build it from source (see below).

This repository contains source code only. No prebuilt binaries are published here or in GitHub Releases.

**Website:** [omer-faruk-g.github.io/Photon-Pulse-Launcher](https://omer-faruk-g.github.io/Photon-Pulse-Launcher/) (English / Türkçe) with guides and **Live Build & Download**: GitHub Actions compiles the current source on demand (`.github/workflows/on-demand-build.yml`), runs the tests and hands you a ZIP with SHA-256 fingerprints. The build exists only as a workflow artifact that GitHub deletes after one day. Website source: `docs/` (published by `.github/workflows/pages.yml`); build bridge: `bridge/`.

### Support the project

[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-support-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/ohe1017fgb)

If you find this project useful, you can support its development on **[Buy Me a Coffee](https://buymeacoffee.com/ohe1017fgb)**.

### Supporters

Thank you to everyone who helps PPL get better:

- **@@NAME@@**: tester

### Architecture

| Component | Language | Description |
|-----------|----------|-------------|
| `launcher/` | C++ (Win32 / Linux, GLFW + Dear ImGui) | Native launcher: settings UI, modpack install and sync, game start |
| `mod/` | Java (Fabric, Mixin) | Universal HybridEngine Fabric mod: `core/` (version independent) + adapters per Minecraft version (`adapters/`) |
| `native/` | C++ (JNI) + LuaJIT | Native engine (`engine.dll` / `libengine.so`): frame statistics, AVX2 / NEON culling, background process control, Lua controller |
| `mobile/` | Bash | Android ARM64 (NDK) engine build and ARM64 tests; guide for Zalith / PojavLauncher |
| `bundled_modpack/` | config | Configuration and manifest of the bundled performance modpack |
| `tools/` | PowerShell / Bash | Build and install scripts |

### What's new in v7.0
- **Native macOS** (macOS 11+, one Universal build for Apple Silicon M1-M4 and Intel): Cocoa window through GLFW, Retina-sharp text, Cmd shortcuts (Cmd+W, Cmd+M, Cmd+, for Settings), data in `~/Library/Application Support/PhotonPulse/Launcher`, Minecraft in `~/Library/Application Support/minecraft`, `PhotonPulseLauncher.app` bundle.
- **HybridEngine** `libhybridengine.dylib`: arm64 NEON + x86_64 AVX2 slices in one file. macOS caps OpenGL at 4.1, so Hi-Z culling and frame generation stay off there; the hardware profile suggests a "macOS safe" setup. Vulkan is only detected through MoltenVK.
- **PPL Guard** on macOS: YARA rules, ClamAV if installed (Homebrew paths too) and a note for files carrying the `com.apple.quarantine` flag.
- **Java**: Mojang's arm64 / x64 runtimes for macOS, Eclipse Temurin (Adoptium) as a SHA-256-checked fallback.
- **Live Build** on the website builds a macOS `.app.zip` on GitHub's `macos-latest` runner. Not notarized: open it once via System Settings > Privacy & Security > Open Anyway.

### What's new in v6.4

- **Security audit and hardening** of everything added in v6.3, plus a re-check of v6.2 (paths, downloads, commands, memory, tokens). Details in [docs/security.md](docs/security.md)
- Multi-core culling: fixed a race where a late worker thread could write into the previous call's visibility buffer (memory corruption risk). Verified with ThreadSanitizer
- PPL Guard: Quarantine and Delete only work on a regular file inside the folder you scanned (a fake antivirus output line, `..` or a symlink cannot point them elsewhere). Quarantine never deletes the original if the copy is incomplete, and Restore checks SHA-256 and never writes through a symlink. Correct Windows argument quoting for Defender
- Fair-Play: the guest only signs a 16-byte challenge, the host rejects malformed mod lists (control characters, more than 1024 mods, unsorted) and keeps pending challenges in a small, expiring table

### What's new in v6.3

- **PPL Guard (PPLG)**: a separate scanner program, `pplg.exe` / `pplg`, next to the launcher. Settings > **Security (PPLG)** scans the active category's `mods/`, your Downloads folder, or any file or folder you pick or drop. It uses libyara with PPL's own rules (Fractureiser markers, Discord token and webhook stealers, browser credential theft, `Runtime.exec` / `ProcessBuilder`, encoded PowerShell, download-and-run, hidden scripts and Windows binaries inside jars). Jars and nested jars are opened in memory with zip-bomb limits. After YARA it asks the operating system engine too (Microsoft Defender `MpCmdRun.exe` on Windows, `clamscan` on Linux if installed). The report card offers **Quarantine**, **Delete** (with confirmation) and a **VirusTotal** SHA-256 link. Nothing is moved or deleted unless you press the button. PPLG never runs while the game is open, and the native FPS engine (`engine.dll` / `libengine.so`) contains no scanner code. Limits: this is an on-demand scanner, not real-time protection, and rules only catch known patterns
- **PPL Fair-Play (LAN)**: an opt-in switch on the new **LAN & Fair-Play** page for the world owner (HybridEngine 1.21.7-1.21.8). When your world is open to LAN, each friend's HybridEngine sends its mod list and jar hash in a signed handshake. Friends without HybridEngine, or with a mod on the blocklist (Wurst, Meteor, LiquidBounce, Baritone, x-ray and similar), are refused with a message that names the mods to turn off. Light server-side checks then set back or remove guests who fly, move too fast or hit from too far. Limits: the list is reported by the friend's own game, so a modified client can lie. Fair-Play is a deterrent for friendly LAN games, not anti-cheat
- **Multi-core culling**: large section lists (high render distance) are frustum-culled on up to 4 extra worker threads. The result is bit-for-bit the same as the single-thread AVX2 / NEON path (unit-tested). The workers sleep when idle
- **Hardware profile** (Settings > Performance): suggests a Low / Balanced / High / Ultra starting point from the GPU probe, CPU cores and RAM. It only changes settings when you press **Apply**. Measure with F9 to confirm
- **Pro Client look**: the cream theme is gone. New default **Carbon** (`#0F1115` background, `#171A21` glass panels with 1 px light borders, 8-10 px corners) with the **Aurora** emerald-to-cyan accent (`#10B981` to `#06B6D4`). Calm Obsidian and the other accents remain. Thin icon-only left navigation with hover labels and the account box at the bottom, a category bar on top, a hero card with the active category, version, graphics backend, mod count, a large PLAY button and a quick server join box, and a right panel with the rotating 3D skin, your hardware and the last F9 benchmark. Existing users are moved to Carbon + Aurora once (a manually picked accent is kept)
- Not done in v6.3: no custom Vulkan pipeline cache or memory pools inside Minecraft's renderer (that code belongs to Mojang / VulkanMod), so Vulkan is not promised to be faster than OpenGL

### What's new in v5.1

- **Tidy launcher folder (v6.1)**: files the launcher generates (`gfx-probe.json` / `.log`, `launcher.log`, `game_output.log`, `bgwatch.log`, test outputs) no longer land next to the exe (for example on the Desktop). They go to `%LOCALAPPDATA%\PhotonPulse\Launcher` on Windows and `~/.local/state/photonpulse-launcher` on Linux; old copies next to the exe are moved there on the next start. `launcher.json` stays where it was. A `portable.txt` next to the exe keeps everything in `ppl-veri/` beside it; `PPL_DATA_DIR` overrides the folder. The path is shown in Settings > General
- **Two signature themes** (Settings > General, live previews): **Calm Obsidian** (default: deep charcoal-navy `#181A20`, sage `#8BA888` and terracotta `#E07A5F` accents, soft off-white text `#F4F1EA`) and **Warm Daylight** (cream `#FAF8F5`, charcoal text `#2D3142`). Sage and terracotta are too light to read as text on cream (2.5:1 and 2.8:1), so in Warm Daylight text, links and focus rings use their darker tones (`#4F6B4D`, `#A84E36`, both above 4.5:1). A unit test checks every theme and accent against WCAG contrast. The v3.6 accents (Photon Blue, Emerald, Ruby, Violet) are still available; the old default Photon Blue becomes Sage on upgrade
- **Frosted glass cards** with 18 px corners, thin translucent borders and roomier padding. The frosted look comes from a pre-blurred copy of the backdrop (soft organic sage and terracotta shapes) that is rebuilt only when the window size, theme or accent changes, so there is no per-frame blur pass
- **150 ms transitions** between sidebar sections, settings tabs and categories, 150 ms theme color blending, hover lift on buttons, category pills and Catalog Market cards, and a keyboard focus ring (Tab / arrow keys). "Reduce animations" turns sliding off. While the game runs every animation stops and the launcher loop sleeps (0 FPS cost, unchanged)
- **First-run welcome wizard** (3 steps): theme, a hardware summary (GPU and Vulkan status from the v5.0 probe, CPU, memory with a one-click recommended `-Xmx`), and a PvP / Survival / SMP starting category. Existing users are not interrupted; they see a one-time "new look" banner instead. It can be reopened from Settings > General
- **Frame time chart** in Mod FPS Analysis: the mod keeps a per-second average and worst frame time for the last 30 minutes (one add and one compare per frame, only while analysis is on) and writes it to `analysis/last.json`; the launcher draws a smooth curve with 60 / 30 FPS reference lines after the game closes. It is not drawn live while the game runs, because the launcher deliberately does not render then
- Thin, consistent vector icons (1.5-2 px strokes) with new Sun, Moon, Sword, Tree, Chip, Sparkle and Chart icons, and a clearer type scale (28 / 21 / 19 / 17 px)

### What's new in v5.0

- **Dual graphics backend (OpenGL / Vulkan)**: HybridEngine detects the renderer the game actually uses (Minecraft 26.4+ built-in Vulkan, VulkanMod, or OpenGL) and routes itself accordingly. No setting is required. The in-game HUD shows `Backend: Vulkan` or `Backend: OpenGL`
- **Native Vulkan module** in the C++ engine: the Vulkan loader is loaded at runtime (`vulkan-1.dll` / `libvulkan.so.1`), so a system without Vulkan does not crash. A surfaceless probe reads the GPU, driver and extensions and decides which render features are safe. Missing features are written to the log as one clean line each
- **Render scale and CAS on 26.4**, on both Vulkan and OpenGL: the world is drawn smaller through Minecraft's own renderer-neutral API (no raw GL or Vulkan calls) and upscaled with optional CAS sharpening; the GUI stays at 100%. Set it in Settings > Performance; a change applies the next time the game starts. At 100% no hook is installed. Not applied while Iris is installed
- **Safe fallback**: old GPUs, software drivers, Zink and mobile drivers only get the features they support. If 26.4 crashes while starting on Vulkan, the launcher offers "Retry with OpenGL" and Auto mode switches that driver to OpenGL
- **Launcher**: Settings > Performance > "Graphics Backend: Auto (recommended) / Vulkan / OpenGL". On 26.4+ the game's Graphics API option is set for you. On 1.21.4 and 1.21.11, Vulkan means VulkanMod (installed from Modrinth after confirmation; Sodium and Iris are set aside while it is active). 1.21.7-1.21.8 has no VulkanMod build and stays on OpenGL. The driver probe runs in a separate process so a broken driver cannot take the launcher down
- **Reports**: the F9 benchmark card and the Mod FPS Analysis report show the active graphics backend
- Honest limits: frame generation (F8) and Hi-Z culling still run only on the 1.21.7-1.21.8 OpenGL path. On Vulkan they stay off (Hi-Z is planned for v5.1, frame generation is a v5.2 research item). No feature claims zero added latency

### What's new in v4.1

- **Catalog Market** (new sidebar section): community packs from a zero-storage catalog. The catalog repository ([omer-faruk-g/PPL-Catalog](https://github.com/omer-faruk-g/PPL-Catalog)) holds only a light `catalog-index.json` and one small JSON manifest per pack, never a jar. Cards show name, author, tag (PvP, Survival, SMP, Low-end, Mobile), Minecraft version, mod count and the author's F9 benchmark; filter by tag and version, search, sort
- **One-click install**: **Install** downloads only the pack manifest (checked against the catalog's SHA-256), shows the mods, RAM, HUD boxes and quick commands, then downloads every jar straight from `cdn.modrinth.com` and verifies size, SHA-1, SHA-512 and SHA-256. A new category is created with the pack's settings. Updates download only changed jars; removed ones go to `.ppl_old/`
- **Pack for Catalog** (right-click a category): hashes every jar, finds it on Modrinth (SHA-512, since Modrinth does not look up SHA-256), leaves out anything Modrinth cannot verify and tells you why, writes `<.minecraft>/photonpulse/exports/<id>.pplpack.json` and opens the catalog's issue form with a short pack code. A GitHub Actions bot rebuilds the full manifest from Modrinth, downloads and hashes each jar itself, and opens a pull request for review
- Nothing runs while the game is open: the Catalog Market pauses and Install / Pack are disabled (0 FPS cost)

### What's new in v4.0

- **Smart categories** on the Home screen: PvP, Survival and SMP by default, plus **+** for unlimited custom categories (right-click to rename, move or delete). Each category keeps its own Minecraft version, loader, mod folder, game folder (worlds and options), HUD boxes, quick commands and memory in `launcher.json` (`categories`, `activeCategory`), and switches with one click. The existing setup becomes the PvP category unchanged
- **Universal HybridEngine jar** (`hybridengine-4.0.0.jar`): one file for 1.21.4, 1.21.7-1.21.8, 1.21.11 and 26.4. Only the adapter for the running version is loaded. The full render feature set (render scale, CAS, frame generation, Hi-Z, player culling, zoom) stays on 1.21.7-1.21.8; on 1.21.4, 1.21.11 and 26.4 the engine, HUD, quick commands and Mod FPS Analysis run. On **26.4** (Vulkan by default) nothing touches OpenGL, so the mod is safe on both renderers; the launcher shows a short note when Vulkan is active
- **Mod FPS Analysis** (`[ ] Mod FPS Analizi`, Performance page and HUD card): zero cost when off. When on, a background sampler (default every 10 ms) attributes render-thread time to mods (Mixin handlers included) and reports each mod's ms per frame and the worst one. **F9** in game saves a benchmark; the launcher turns it into a shareable vector **PNG card** (GPU, CPU, version, category, average / peak / 1% low FPS, top mods) in `screenshots/`
- **Quick-Play**: favorite servers with a one-click **Connect** (Direct Launch via `--quickPlayMultiplayer`, the category switches first) and single-key in-game commands (`/hub`, `/spawn`, `/lobby` or your own, up to 9, not while chat or a menu is open)
- **.mrpack Export** (download icon on the category bar, or right-click a category): the selected category becomes one Modrinth modpack file in `<.minecraft>/photonpulse/exports/`. Mods that are on Modrinth are linked, everything else (HybridEngine included), configs and HUD settings go inside. Import it in **Zalith Launcher or PojavLauncher** on Android, or in Prism / Modrinth App
- **Android ARM64**: the universal jar can carry the ARM64 engine (`natives/android-arm64/libengine.so`, NEON culling, LuaJIT ARM64) built with `mobile/build_android.sh`. See [mobile/README.md](mobile/README.md) for what works on phones
- The launcher installs **every Minecraft version** (first alpha to 26.4, snapshots included)

### Features

- **Render scale** from 5% to 100% (world only; the GUI always renders at 100%)
- **CAS sharpening** (port of AMD FidelityFX Contrast Adaptive Sharpening, MIT)
- **Frame generation** (x2 / x3 presented frames)
- **Display refresh / 60 Hz present limit**: the game loop runs uncapped while buffer swaps happen only at the display refresh rate
- **Game Mode**: throttles or suspends selected background processes while playing
- **Star rendering toggle** (disable stars)
- **Ultra Benchmark mode** (sky-only scene, skips terrain updates and non-player ticking). The screen still receives display-rate frames (60 on a 60 Hz panel); on the other loop frames the GUI, the final screen copy, the main/world target clears and the whole world pass (camera, lighting, fog, sky and the world upscale) are skipped. Those frames send no draw calls to the GPU (empty frames), so its loop FPS is not comparable to normal play
- **Multiplayer player culling** (`feature.playerCull`): other players outside the view frustum (AVX2 batch test) or whose 16³ sections are not in Sodium's visibility graph (behind walls, hills, underground) are not drawn at all: model, armor, held item, cape, name tag and shadow. Glowing players, players within 6 blocks and spectator mode are exempt. Render-only: no packet is dropped or changed
- **Player particle cutter** (`feature.playerParticles`, `playerParticles.self`, `playerParticles.packets`): particles caused by other players (sprint dust, potion swirls, crits, totems, server particles right next to a player) are never created
- **Cape / elytra freeze** (`feature.capeFreeze`): capes and elytra wings stay in a fixed pose
- **Player LOD** (`feature.playerLod`, 7.1.1): for other players farther than `playerLod.detail` (24 blocks) the cape, stuck arrows / bee stingers and shoulder parrots are not drawn; beyond `playerLod.name` (40) the name tag and the score line under it; beyond `playerLod.shadow` (12) the shadow. Thresholds halve under load (pressure >= 2, never below 6 blocks, so your own character in third person is never affected). Model, armor and held item are always drawn (PvP information). `0` turns a rule off
- **Real display refresh on Android**: the Android GLFW layer always reports 60 Hz, so the present limit sent only 60 frames to 120/144 Hz phones. PPL Android passes the real rate (`-Dhybridengine.displayHz`)
- **Multi-version support via ViaFabricPlus**: connect to servers from 1.8.x to 1.21.7
- **Minecraft 1.21.4 and later** (up to the latest release) with Fabric or Quilt. HybridEngine runs on 1.21.4, 1.21.7-1.21.8, 1.21.11 and 26.4 (v4.0 universal jar); other versions start without it. Game files and the matching Java runtime are downloaded on the first PLAY
- **Mod folder**: drop Fabric/Quilt mod jars into `<.minecraft>/photonpulse/mods`. On PLAY the launcher scans them, can switch to the newest version that fits all of them, downloads missing dependencies from Modrinth and syncs them into the profile. Forge and NeoForge mods are not supported
- **VirusTotal bridge in the mod scanner** (no API key, no launcher server): on PLAY, jars in the mod folder are looked up on Modrinth by SHA-512 before they are synced. For a jar Modrinth does not know, the launcher asks whether to check it on VirusTotal in your own browser. **Yes** computes its SHA-256 locally, opens `https://www.virustotal.com/gui/file/<sha256>` and holds the mod (`photonpulse/mods/.hold/`, not added to the game) until you pick **Approve mod** or **Disable**; **No** is saved to `launcher.json` (`askVirusTotal`); **Not now** skips the question for this session only
- **PvP HUD modules** (1.21.7 HybridEngine profile): four checkboxes on the Play page: **FPS counter**, **CPS counter** (left / right click), **Ping** (real in-game ping/pong round trip once per second, falls back to the tab-list value) and **Smooth optical zoom** (hold `C` by default, `zoomKey` / `zoomFactor` in `launcher.json`; the mouse wheel changes the zoom and mouse sensitivity drops with it). Choices are saved to `launcher.json` and written to `hybridengine.properties` (`hud.*`) on PLAY. An unticked module's mixin is never applied and its classes are never loaded, so it costs nothing in game
- **Modrinth store and updater** (Mods > Store): live search through the public Modrinth API for the selected Minecraft version and loader, one-click install into `<.minecraft>/photonpulse/mods` with SHA-512 verification and automatic required dependencies, and a one-click update check for installed mods (old jars are kept in `photonpulse/mods/.ppl_old/`)
- **Modern interface (v3.6)**: emoji-free design on an Obsidian Dark background with translucent glass cards, 1 px borders and layered soft shadows. All icons are vector shapes drawn by the launcher (no icon font or images). Smooth ease-out tab transitions, hover glow and the light sweep on the PLAY button. Five sections: Home, Mods, Appearance, Friends, Settings (General, Accounts, Performance). Accent color Photon Blue, Emerald, Ruby or Violet (`launcher.json` `accent`). While the game runs the launcher draws nothing and its animations stop (optionally it minimizes itself, `minimizeOnPlay`); it also no longer redraws while idle, only when something changes
- **Smart crash doctor**: when the game exits with a non-zero code, the launcher reads this run's crash report, `latest.log` and game output, detects the cause (missing or wrong dependency, incompatible mod, wrong Minecraft version, duplicate mod, mixin failure, memory, Java version, GPU driver) and shows a plain summary in the selected language with one-click fixes: move the culprit mod to `photonpulse/mods/.disabled_by_ppl/` (undo on the Mods page), install the missing dependency from Modrinth, or change memory
- **Friends and mod-free LAN sharing (v3.4)**: a *Friends* tab. Add friends with a one-time **18-character invite code** (`[A-Za-z0-9]`, 62^18 combinations, generated with `BCryptGenRandom` / `/dev/urandom`, shown as `Ab3xYz-Q9kLmN-7pRsTu`, valid for 24 hours; only its SHA-256 goes to the server) or by a **PhotonChat address** (`CODE@server`). The friend list is kept only in the encrypted `accounts.bin`. Invite codes, friend requests and world notifications need a friend server (`launcher.json` `friendHub`, https only; API in `docs/friend-hub-api.md`, small ready-made server in `server/`)
- **Universal LAN world sharing, no mods, 1.8 to latest**: when you click *Open to LAN* in game, the launcher detects the world (LAN announcement on 224.0.2.60:4445), opens the port on your router with **UPnP** (NAT-PMP as fallback) and gives an invite address `public-IP:port` that anyone can paste into *Multiplayer > Direct Connect*, from any launcher. No relay server: the game talks to players directly, the launcher only renews the router mapping and removes it when the world closes. It does not work behind **CGNAT** or with UPnP disabled; the launcher says so and lets you enter a manually forwarded address. The address reveals your public IP, share it only with people you trust. PPL friends get a **Join** button that starts the right version and connects directly (`--quickPlayMultiplayer`; PPL itself installs 1.21.7 and later)
- **Accounts** stored encrypted in `<.minecraft>/photonpulse/accounts.bin` (Windows DPAPI, Linux ChaCha20-Poly1305), five types:
  - *Offline* (name only)
  - *Password* (name + local password, stored as a PBKDF2-HMAC-SHA256 hash)
  - *Mail* (e-mail + name + local password; no mail is sent)
  - *Microsoft* (device code login through Xbox Live and Minecraft services; needs an Azure app client ID in `launcher.json` as `msClientId`)
  - *PhotonChat* (links the launcher to a PhotonChat account: send a request to `CODE@https://server`, approve it in the app, then enter the code the app shows)
- **In-game account switch** on the title screen (1.21.7 HybridEngine profile)
- **Look studio (skin & cape)**: load a `.png` skin from your PC, look up any player's current skin by name (Mojang), keep a local skin library (`<.minecraft>/photonpulse/skins`), pick an original PPL cape and preview both in 2D or 3D. Works with every account type
- **Signed textures**: *Microsoft* accounts upload the skin to the Mojang account itself (visible on every server and launcher). For any account, the launcher can turn the skin into a Mojang-signed texture through MineSkin (no key needed; optional `mineskinKey` in `launcher.json`; sent as *unlisted* and cached per skin). On servers running **SkinsRestorer** (most Aternos/offline servers) the HybridEngine mod applies it once with `/skin url`, so everyone on that server sees it. Limits: offline accounts cannot show a custom skin on online-mode servers or on offline servers without a skin plugin, and capes cannot be signed (PPL capes are visible only to players running HybridEngine)
- **Launcher language**: Turkish is the source language; other Latin, Cyrillic and Greek script languages are translated once with Google Translate when selected and cached in `<gameDir>/hybridengine/language/<code>.bin`
- Windows and Linux builds for the launcher and the native engine

### Benchmark results

Tested on a GTX 1660 Ti Mobile laptop:

| Scenario | FPS |
|----------|-----|
| Baseline | 380 |
| Normal world / flat world | 1,531 |
| Ultra Benchmark mode (synthetic) | 32,199 average / 34,042 peak |

Results depend on hardware, resolution and settings. The Ultra Benchmark figure is loop FPS from a synthetic benchmark: frames that never reach the screen skip GUI, screen copy, target clears and the whole world pass, so they draw nothing (see the feature list above).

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
git clone --branch v4.5.5 https://github.com/VirusTotal/yara third_party/yara   # PPL Guard
```

`tools/fetch_third_party.sh` fetches all of them at pinned commits. PPL Guard: `tools/build_pplg.ps1` (Windows) or `bash tools/build_pplg.sh` (Linux) builds `pplg` and its tests; put `pplg(.exe)` next to the launcher.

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

Optional Android ARM64 engine (Android NDK r26+, Linux or WSL; must run before the mod build to be embedded):

```
ANDROID_NDK_HOME=<ndk> bash mobile/build_android.sh
bash mobile/test_arm64.sh   # ARM64 tests without NDK or phone (aarch64 cross compiler + qemu-user)
```

The universal mod JAR is `mod/build/libs/hybridengine-<version>.jar` (the `-mc1.21.8` file is an intermediate). The mod build needs network access to `maven.fabricmc.net` for Minecraft 1.21.4, 1.21.7, 1.21.11 and 26.4. `tools/build_mod.ps1` also copies the jar to `%APPDATA%\.minecraft\photonpulse\engine`, where the launcher picks it up for every category.

### License

Copyright (C) 2026 Photon Pulse

This project is licensed under the **GNU Affero General Public License v3.0** (`AGPL-3.0`). See [LICENSE](LICENSE).

If you modify this software, or run a modified version for users over a network, you must make the complete corresponding source code available under the same license.

Third-party components keep their own licenses: LuaJIT (MIT), GLFW (zlib), Dear ImGui (MIT), stb (MIT / public domain), AMD FidelityFX CAS algorithm (MIT), YARA / libyara (BSD-3-Clause, VirusTotal; linked into `pplg` only). Mods in the bundled modpack are not part of this repository and belong to their respective authors.

Minecraft is a trademark of Mojang Studios. This project is not affiliated with or endorsed by Mojang Studios or Microsoft.

---

## Türkçe

### Hazır derlenmiş sürüm

[![Modrinth: çok yakında](https://img.shields.io/badge/Modrinth-%C3%A7ok%20yak%C4%B1nda-1bd96a?logo=modrinth&logoColor=white)](https://modrinth.com/mod/MODRINTH_SLUG)

Kullanıma hazır HybridEngine mod dosyası (`.jar`) çok yakında **[Modrinth](https://modrinth.com/mod/MODRINTH_SLUG)** üzerinde yayınlanacaktır. O zamana kadar kaynaktan derleyebilirsiniz (aşağıya bakın).

Bu repoda yalnızca kaynak kodu bulunur. Hazır derlenmiş dosyalar ne burada ne de GitHub Releases'te yayınlanır.

**Web sitesi:** [omer-faruk-g.github.io/Photon-Pulse-Launcher](https://omer-faruk-g.github.io/Photon-Pulse-Launcher/) (English / Türkçe), rehberler ve **Canlı Derle ve İndir**: GitHub Actions güncel kaynağı istek üzerine derler (`.github/workflows/on-demand-build.yml`), testleri çalıştırır ve SHA-256 parmak izleriyle bir ZIP verir. Derleme yalnızca GitHub'ın bir gün sonra sildiği bir iş akışı artifact'ı olarak bulunur. Site kaynağı: `docs/` (`.github/workflows/pages.yml` ile yayınlanır), derleme köprüsü: `bridge/`.

### Projeyi destekle

[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-destek%20ol-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/ohe1017fgb)

Projeyi faydalı bulduysanız geliştirilmesine **[Buy Me a Coffee](https://buymeacoffee.com/ohe1017fgb)** üzerinden destek olabilirsiniz.

### Destek olanlar

PPL'in gelişmesine yardım eden herkese teşekkürler:

- **@@NAME@@**: test kullanıcısı (tester)

### Mimari

| Bileşen | Dil | Açıklama |
|---------|-----|----------|
| `launcher/` | C++ (Win32 / Linux, GLFW + Dear ImGui) | Native launcher: ayar arayüzü, modpack kurulumu ve eşitleme, oyunu başlatma |
| `mod/` | Java (Fabric, Mixin) | Evrensel HybridEngine Fabric modu: `core/` (sürümden bağımsız) + Minecraft sürümü başına adaptörler (`adapters/`) |
| `native/` | C++ (JNI) + LuaJIT | Native motor (`engine.dll` / `libengine.so`): kare istatistikleri, AVX2 / NEON budama, arka plan süreç kontrolü, Lua denetleyici |
| `mobile/` | Bash | Android ARM64 (NDK) motor derlemesi ve ARM64 testleri; Zalith / PojavLauncher rehberi |
| `bundled_modpack/` | config | Paketle gelen performans modpack'inin ayarları ve manifesti |
| `tools/` | PowerShell / Bash | Derleme ve kurulum betikleri |

### v7.0'daki yenilikler
- **Yerel macOS desteği** (macOS 11+, Apple Silicon M1-M4 ve Intel için tek Universal paket): GLFW üzerinden Cocoa pencere, Retina'da keskin yazı, Cmd kısayolları (Cmd+W, Cmd+M, Ayarlar için Cmd+,), veriler `~/Library/Application Support/PhotonPulse/Launcher`, Minecraft `~/Library/Application Support/minecraft` altında, `PhotonPulseLauncher.app` paketi.
- **HybridEngine** `libhybridengine.dylib`: arm64 NEON + x86_64 AVX2 dilimleri tek dosyada. macOS OpenGL'i 4.1'de sınırlar; Hi-Z ve kare üretimi orada kapalı kalır, donanım profili "macOS güvenli" öneri yapar. Vulkan yalnızca MoltenVK ile algılanır.
- **PPL Guard** macOS'ta: YARA kuralları, yüklüyse ClamAV (Homebrew yolları dahil) ve `com.apple.quarantine` işaretli dosyalar için bilgi satırı.
- **Java**: Mojang'ın macOS arm64 / x64 çalışma zamanları, yedek olarak SHA-256 doğrulamalı Eclipse Temurin (Adoptium).
- Sitedeki **Canlı Derle**, GitHub'ın `macos-latest` makinesinde `.app.zip` üretir. Notarize edilmedi: ilk açılışta Sistem Ayarları > Gizlilik ve Güvenlik > Yine de Aç.

### v6.4'teki yenilikler

- v6.3'te gelen her şeyin **güvenlik denetimi ve sertleştirmesi**, ayrıca v6.2 yüzeylerinin (yollar, indirmeler, komutlar, bellek, jetonlar) yeniden denetimi. Ayrıntılar: [docs/security.md](docs/security.md)
- Çok çekirdekli culling: geç uyanan bir iş parçacığının bir önceki çağrının görünürlük tamponuna yazabildiği yarış durumu düzeltildi (bellek bozulması riski). ThreadSanitizer ile doğrulandı
- PPL Guard: Karantinaya Al ve Sil yalnızca taradığın klasörün içindeki sıradan bir dosyada çalışır (sahte antivirüs çıktısı, `..` ya da sembolik bağ onları başka yere yönlendiremez). Kopya eksikse asıl dosya silinmez; Geri Yükle SHA-256'yı denetler ve sembolik bağın üzerinden yazmaz. Defender için Windows argüman tırnaklaması düzeltildi
- Fair-Play: konuk yalnızca 16 baytlık meydan okumayı imzalar; dünya sahibi biçim dışı mod listesini (denetim karakteri, 1024'ten çok mod, sırasız) reddeder ve bekleyen el sıkışmaları küçük, süreli bir tabloda tutar

### v6.3'teki yenilikler

- **PPL Guard (PPLG)**: launcher'ın yanında ayrı bir tarayıcı program (`pplg.exe` / `pplg`). **Güvenlik (PPLG)** sekmesi aktif kategorinin `mods/` klasörünü, İndirilenler'i ya da seçtiğin/sürüklediğin herhangi bir dosya veya klasörü tarar. libyara ve PPL'in kendi kurallarını kullanır (Fractureiser izleri, Discord token ve webhook hırsızları, tarayıcı şifre hırsızlığı, `Runtime.exec` / `ProcessBuilder`, kodlanmış PowerShell, indir-çalıştır, jar içinde gizli betik ve Windows ikilileri). Jar'lar ve iç içe jar'lar bellekte, zip bombası sınırlarıyla açılır. YARA'dan sonra işletim sisteminin motoru da çalışır (Windows'ta Microsoft Defender `MpCmdRun.exe`, Linux'ta kuruluysa `clamscan`). Rapor kartında **Karantinaya Al**, **Sil** (onaylı) ve **VirusTotal** SHA-256 bağlantısı vardır. Düğmeye basmadıkça hiçbir dosya taşınmaz ya da silinmez. Oyun açıkken PPLG çalışmaz; FPS motorunda (`engine.dll` / `libengine.so`) tarama kodu yoktur. Sınırlar: bu, isteğe bağlı bir tarayıcıdır, gerçek zamanlı koruma değildir ve kurallar yalnızca bilinen kalıpları yakalar
- **PPL Fair-Play (LAN)**: yeni **LAN ve Fair-Play** sayfasında dünya sahibi için isteğe bağlı anahtar (HybridEngine 1.21.7-1.21.8). Dünya LAN'a açıkken her arkadaşın HybridEngine'i mod listesini ve jar özetini imzalı bir el sıkışmayla gönderir. HybridEngine'i olmayan ya da blok listesindeki bir modu (Wurst, Meteor, LiquidBounce, Baritone, x-ray ve benzeri) olan arkadaş, kapatması gereken modları söyleyen bir mesajla reddedilir. Hafif sunucu denetimleri uçan, fazla hızlı giden ya da çok uzaktan vuran konuğu geri çeker ya da atar. Sınırlar: liste arkadaşın kendi oyunundan gelir, değiştirilmiş bir istemci yalan söyleyebilir. Fair-Play arkadaş LAN oyunları için caydırıcıdır, hile koruması değildir
- **Çok çekirdekli culling**: büyük section listeleri (yüksek görüş mesafesi) en fazla 4 ek iş parçacığında frustum culling'den geçer. Sonuç tek çekirdekli AVX2 / NEON yoluyla bit bit aynıdır (birim testli). İşçiler boştayken uyur
- **Donanım profili** (Ayarlar > Performans): GPU yoklaması, çekirdek ve RAM'den Düşük / Dengeli / Yüksek / Ultra başlangıç önerir. Yalnızca **Uygula**'ya basınca ayar değiştirir. F9 ile ölçerek doğrula
- **Pro Client görünümü**: krem tema kaldırıldı. Yeni varsayılan **Karbon** (`#0F1115` zemin, 1 px açık kenarlı `#171A21` cam paneller, 8-10 px köşeler) ve zümrütten camgöbeğine **Aurora** vurgusu (`#10B981` > `#06B6D4`). Sakin Gece ve diğer vurgular duruyor. Üzerine gelince etiket gösteren ince ikonlu sol menü ve altta hesap kutusu, üstte kategori çubuğu, ortada aktif kategori, sürüm, grafik arka ucu, mod sayısı, büyük OYNA düğmesi ve hızlı sunucu kutusu olan vitrin kartı, sağda dönen 3D skin, donanım ve son F9 ölçümü. Mevcut kullanıcılar bir kez Karbon + Aurora'ya geçirilir (elle seçilen vurgu korunur)
- v6.3'te yapılmayanlar: Minecraft'ın çizicisinin içine özel Vulkan pipeline önbelleği ya da bellek havuzu eklenmedi (o kod Mojang'a / VulkanMod'a ait), bu yüzden Vulkan'ın OpenGL'den hızlı olacağı vaat edilmez

### v5.1'deki yenilikler

- **Düzenli launcher klasörü (v6.1)**: launcher'ın ürettiği dosyalar (`gfx-probe.json` / `.log`, `launcher.log`, `game_output.log`, `bgwatch.log`, test çıktıları) artık exe'nin yanına (ör. Masaüstü) yazılmaz. Windows'ta `%LOCALAPPDATA%\PhotonPulse\Launcher`, Linux'ta `~/.local/state/photonpulse-launcher` klasörüne gider; exe yanındaki eski kopyalar bir sonraki açılışta oraya taşınır. `launcher.json` yerinde kalır. Exe'nin yanına `portable.txt` koyarsan her şey yanındaki `ppl-veri/` klasöründe tutulur; `PPL_DATA_DIR` klasörü değiştirir. Yol Ayarlar > Genel'de görünür
- **İki imza tema** (Ayarlar > Genel, canlı önizleme): **Sakin Gece** (varsayılan: derin kömür-lacivert `#181A20`, adaçayı `#8BA888` ve terakota `#E07A5F` vurgular, kırık beyaz metin `#F4F1EA`) ve **Sıcak Gün Işığı** (krem `#FAF8F5`, kömür metin `#2D3142`). Adaçayı ve terakota krem zeminde metin olarak okunamayacak kadar açıktır (2,5:1 ve 2,8:1). Bu yüzden Sıcak Gün Işığı'nda metin, bağlantı ve odak halkası bu renklerin koyu tonlarını kullanır (`#4F6B4D`, `#A84E36`, ikisi de 4,5:1 üstü). Bir birim testi her tema ve vurgu için WCAG kontrastını denetler. v3.6 vurguları (Photon Mavi, Zümrüt, Yakut, Mor) seçilebilir kalır, eski varsayılan Photon Mavi güncellemede Adaçayı olur
- **Buzlu cam kartlar**: 18 px köşe, ince yarı saydam kenarlık, daha ferah iç boşluk. Buzlu görünüm, zeminin (yumuşak organik adaçayı ve terakota lekeleri) önceden bulanıklaştırılmış kopyasından gelir. Bu kopya yalnızca pencere boyutu, tema ya da vurgu değişince yeniden üretilir, kare başına bulanıklık işi yoktur
- **150 ms geçişler**: sol menü bölümleri, Ayarlar sekmeleri ve kategoriler arasında solma ve kayma, 150 ms tema renk geçişi, butonlarda, kategori haplarında ve Katalog Pazarı kartlarında hover yükselmesi ve klavyeyle gezinirken odak halkası. "Animasyonları azalt" kaymayı kapatır. Oyun açıkken tüm animasyonlar durur ve launcher döngüsü uyur (0 FPS maliyeti, değişmedi)
- **İlk açılış karşılama sihirbazı** (3 adım): tema, donanım özeti (v5.0 yoklamasından ekran kartı ve Vulkan durumu, işlemci, bellek ve tek tıkla önerilen `-Xmx`) ve PvP / Survival / SMP başlangıç kategorisi. Mevcut kullanıcıların akışı bölünmez, bir kez "yeni görünüm" şeridi görürler. Ayarlar > Genel'den yeniden açılabilir
- **Kare süresi grafiği** (Mod FPS Analizi): mod, son 30 dakika için saniye başına ortalama ve en kötü kare süresini tutar (kare başına bir toplama ve bir karşılaştırma, yalnızca analiz açıkken) ve `analysis/last.json`'a yazar. Launcher oyun kapanınca 60 / 30 FPS referans çizgili yumuşak bir eğri çizer. Oyun açıkken canlı çizilmez, çünkü launcher o sırada bilerek çizim yapmaz
- İnce ve tutarlı vektör ikonlar (1,5-2 px çizgi), yeni Güneş, Ay, Kılıç, Ağaç, Çip, Parıltı ve Grafik ikonları, daha belirgin yazı hiyerarşisi (28 / 21 / 19 / 17 px)

### v5.0'daki yenilikler

- **Çift grafik arka ucu (OpenGL / Vulkan)**: HybridEngine oyunun gerçekte kullandığı çiziciyi (Minecraft 26.4+ yerleşik Vulkan, VulkanMod ya da OpenGL) kendisi algılar ve buna göre çalışır. Hiçbir ayar gerekmez. Oyun içi HUD `Backend: Vulkan` ya da `Backend: OpenGL` gösterir
- **C++ motorunda native Vulkan modülü**: Vulkan loader çalışma anında yüklenir (`vulkan-1.dll` / `libvulkan.so.1`), Vulkan olmayan sistemde oyun çökmez. Yüzeysiz yoklama ekran kartını, sürücüyü ve uzantıları okur, hangi çizim özelliğinin güvenli olduğuna karar verir. Eksik özellikler log'a tek satırlık temiz uyarı olarak yazılır
- **26.4'te render ölçeği ve CAS**, hem Vulkan hem OpenGL'de: dünya Minecraft'ın çiziciden bağımsız kendi API'siyle (ham GL ya da Vulkan çağrısı yok) küçük çizilir ve isteğe bağlı CAS keskinleştirmesiyle büyütülür, arayüz %100 kalır. Ayarlar > Performans'tan seçilir, değişiklik oyun yeniden açılınca geçerli olur. %100'de hiçbir kanca kurulmaz. Iris yüklüyken uygulanmaz
- **Güvenli geri dönüş**: eski ekran kartları, yazılım sürücüler, Zink ve mobil sürücüler yalnızca desteklenen özellikleri alır. 26.4 Vulkan ile açılırken çökerse launcher "OpenGL ile tekrar dene" sunar ve Otomatik mod o sürücüde OpenGL'e geçer
- **Launcher**: Ayarlar > Performans > "Grafik Arka Ucu: Otomatik (Önerilen) / Vulkan / OpenGL". 26.4+ için oyunun Graphics API ayarı otomatik yapılır. 1.21.4 ve 1.21.11'de Vulkan, VulkanMod demektir (onaydan sonra Modrinth'ten kurulur, etkinken Sodium ve Iris kenara alınır). 1.21.7-1.21.8 için VulkanMod yapısı yoktur, OpenGL'de kalır. Sürücü yoklaması ayrı bir süreçte çalışır, bozuk bir sürücü launcher'ı düşüremez
- **Raporlar**: F9 benchmark kartı ve Mod FPS Analizi raporu etkin grafik motorunu gösterir
- Açık sınırlar: kare üretimi (F8) ve Hi-Z culling hâlâ yalnızca 1.21.7-1.21.8 OpenGL hattında çalışır. Vulkan'da kapalı kalır (Hi-Z v5.1'de planlandı, kare üretimi v5.2 araştırması). Hiçbir özellik "sıfır ek gecikme" iddiasında bulunmaz

### v4.1'deki yenilikler

- **Katalog Pazarı** (sol menüde yeni bölüm): sıfır depolamalı katalogdan topluluk paketleri. Katalog deposu ([omer-faruk-g/PPL-Catalog](https://github.com/omer-faruk-g/PPL-Catalog)) yalnızca hafif bir `catalog-index.json` ve paket başına küçük bir JSON manifest tutar, hiçbir jar barındırmaz. Kartlarda ad, yapımcı, etiket (PvP, Survival, SMP, Düşük Sistem, Mobil), Minecraft sürümü, mod sayısı ve yapımcının F9 benchmark sonucu görünür. Etikete ve sürüme göre filtreleme, arama ve sıralama yapılabilir
- **Tek tıkla kurulum**: **Kur** yalnızca paketin manifestini indirir (katalogdaki SHA-256 ile denetlenir), modları, RAM'i, HUD kutucuklarını ve kısa komutları gösterir, sonra her jar'ı doğrudan `cdn.modrinth.com` adresinden indirip boyut, SHA-1, SHA-512 ve SHA-256 ile doğrular. Paketin ayarlarıyla yeni bir kategori açılır. Güncellemede yalnızca değişen jar'lar iner, çıkarılanlar `.ppl_old/` klasörüne taşınır
- **Katalog için Paketle** (kategoriye sağ tık): her jar'ın özetini çıkarır, Modrinth'te bulur (SHA-512 ile, çünkü Modrinth SHA-256 ile arama yapmaz), Modrinth'in doğrulayamadığı dosyaları dışarıda bırakıp nedenini gösterir, `<.minecraft>/photonpulse/exports/<kimlik>.pplpack.json` yazar ve katalog deposunun Issue formunu kısa bir paket koduyla açar. GitHub Actions botu tam manifesti Modrinth'ten yeniden üretir, her jar'ı kendisi indirip özetler ve onay için PR açar
- Oyun açıkken hiçbir şey çalışmaz: Katalog Pazarı duraklar, Kur ve Paketle kapalıdır (0 FPS maliyeti)

### v4.0'daki yenilikler

- **Akıllı kategoriler** Ana Ekran'da: varsayılan PvP, Survival ve SMP, ayrıca **+** ile sınırsız özel kategori (sağ tık: ad değiştir, taşı, sil). Her kategori kendi Minecraft sürümünü, yükleyicisini, mod klasörünü, oyun klasörünü (dünyalar ve ayarlar), HUD kutularını, kısa komutlarını ve belleğini `launcher.json` içinde (`categories`, `activeCategory`) saklar ve tek tıkla geçer. Mevcut kurulum olduğu gibi PvP kategorisi olur
- **Evrensel HybridEngine jar** (`hybridengine-4.0.0.jar`): 1.21.4, 1.21.7-1.21.8, 1.21.11 ve 26.4 için tek dosya. Yalnızca çalışan sürümün adaptörü yüklenir. Tam çizim özellikleri (render ölçeği, CAS, kare üretimi, Hi-Z, oyuncu culling, zoom) 1.21.7-1.21.8'de kalır; 1.21.4, 1.21.11 ve 26.4'te motor, HUD, kısa komutlar ve Mod FPS Analizi çalışır. **26.4**'te (varsayılan Vulkan) hiçbir şey OpenGL'e dokunmaz, mod iki çizicide de güvenlidir; Vulkan etkinken launcher kısa bir not gösterir
- **Mod FPS Analizi** (`[ ] Mod FPS Analizi`, Performans sayfası ve HUD kartı): kapalıyken maliyeti sıfır. Açıkken arka plandaki örnekleyici (varsayılan 10 ms) çizim iş parçacığının süresini modlara (Mixin işleyicileri dahil) dağıtır, her modun kare başına ms etkisini ve en kötüsünü raporlar. Oyunda **F9** benchmark kaydeder; launcher bunu `screenshots/` içine paylaşılabilir vektör **PNG kart** (GPU, CPU, sürüm, kategori, ortalama / zirve / %1 düşük FPS, en ağır modlar) olarak çizer
- **Hızlı Oyna**: favori sunuculara tek tıkla **Bağlan** (`--quickPlayMultiplayer` ile doğrudan giriş, önce kategori geçer) ve oyun içi tek tuşlu komutlar (`/hub`, `/spawn`, `/lobby` ya da kendi komutların, en çok 9, sohbet ya da menü açıkken çalışmaz)
- **.mrpack Dışa Aktar** (kategori çubuğundaki indirme simgesi ya da kategoriye sağ tık): seçili kategori `<.minecraft>/photonpulse/exports/` içinde tek bir Modrinth modpack dosyası olur. Modrinth'teki modlar bağlantıyla, diğerleri (HybridEngine dahil), ayarlar ve HUD seçimleri paketin içinde gider. Android'de **Zalith Launcher ya da PojavLauncher** ile, masaüstünde Prism / Modrinth App ile içe aktarılır
- **Android ARM64**: evrensel jar, `mobile/build_android.sh` ile derlenen ARM64 motorunu (`natives/android-arm64/libengine.so`, NEON culling, LuaJIT ARM64) taşıyabilir. Telefonda nelerin çalıştığı için [mobile/README.md](mobile/README.md)
- Launcher **her Minecraft sürümünü** kurar (ilk alfadan 26.4'e, snapshot'lar dahil)

### Özellikler

- **Render ölçeği** %5 ile %100 arası (yalnızca dünya; arayüz her zaman %100)
- **CAS keskinleştirme** (AMD FidelityFX Contrast Adaptive Sharpening portu, MIT)
- **Kare üretimi** (Frame Generation, x2 / x3 sunulan kare)
- **Ekran Hz / 60 Hz sunum sınırı**: oyun döngüsü sınırsız çalışır, ekrana kare yalnızca ekran yenileme hızında gönderilir
- **Oyun Modu**: oynarken seçili arka plan süreçlerini kısar veya dondurur
- **Yıldız çizimini kapatma**
- **Ultra Benchmark modu** (yalnızca gökyüzü sahnesi; arazi güncellemesi ve oyuncu dışı tick atlanır). Ekrana yine ekran Hz kadar kare gider (60 Hz panelde 60); döngünün diğer karelerinde GUI, ekrana son kopya, ana/dünya hedefi temizlikleri ve dünya geçişinin tamamı (kamera, ışık, sis, gökyüzü ve dünya büyütmesi) atlanır. Bu kareler GPU'ya çizim göndermez (boş karelerdir), yani döngü FPS'i normal oyunla karşılaştırılamaz
- **Çok oyunculu oyuncu kesme** (`feature.playerCull`): kamera dışındaki (AVX2 toplu test) ya da bulunduğu 16³ parseller Sodium'un görünürlük grafiğinde olmayan (duvar, dağ, yer altı arkası) diğer oyuncular hiç çizilmez: model, zırh, eldeki eşya, pelerin, isim etiketi ve gölge. Parlayan oyuncular, 6 blok içindekiler ve izleyici modu hariç. Yalnızca çizim: hiçbir paket düşürülmez ya da değiştirilmez
- **Oyuncu parçacık kesici** (`feature.playerParticles`, `playerParticles.self`, `playerParticles.packets`): diğer oyuncuların ürettiği parçacıklar (koşu tozu, iksir girdabı, kritik, totem, sunucunun oyuncunun hemen yanına gönderdiği parçacıklar) hiç oluşturulmaz
- **Pelerin / elytra dondurma** (`feature.capeFreeze`): pelerin ve elytra kanatları sabit pozda kalır
- **Oyuncu LOD** (`feature.playerLod`, 7.1.1): `playerLod.detail` (24 blok) ötesindeki diğer oyuncuların pelerini, saplanmış okları / arı iğneleri ve omuz papağanları; `playerLod.name` (40) ötesinde isim etiketi ve altındaki skor satırı; `playerLod.shadow` (12) ötesinde gölgesi çizilmez. Yük altında (baskı >= 2) eşikler yarıya iner, en az 6 blok: üçüncü şahıs kamerada kendi karakterin hiç etkilenmez. Model, zırh ve eldeki eşya her zaman çizilir (PvP bilgisi). `0` o kuralı kapatır
- **Android'de gerçek ekran Hz'i**: Android GLFW katmanı her zaman 60 Hz bildirdiği için sunum sınırı 120/144 Hz telefonlara yalnızca 60 kare gönderiyordu. PPL Android gerçek hızı geçer (`-Dhybridengine.displayHz`)
- **ViaFabricPlus ile çoklu sürüm desteği**: 1.8.x ile 1.21.7 arası sunuculara bağlanma
- **Minecraft 1.21.4 ve sonrası** (en son sürüme kadar), Fabric ya da Quilt ile. HybridEngine 1.21.4, 1.21.7-1.21.8, 1.21.11 ve 26.4'te tam çalışır (v4.0 evrensel jar); v7.2'den beri diğer tüm Fabric 1.14+ sürümlerinde ve Legacy Fabric ile 1.3.1 - 1.13.2 arasındaki 36 sürümde HybridEngine Lite (motor, HUD, kısa komutlar, Mod FPS Analizi) ile açılır. Oyun dosyaları ve uygun Java ilk OYNA'da indirilir
- **Mod klasörü**: Fabric/Quilt mod jar'larını `<.minecraft>/photonpulse/mods` klasörüne bırak. OYNA'da launcher bunları tarar, hepsine uyan en yeni sürüme geçebilir, eksik bağımlılıkları Modrinth'ten indirir ve profile eşitler. Forge ve NeoForge modları desteklenmez
- **Mod tarayıcısında VirusTotal köprüsü** (API anahtarı ve launcher sunucusu yok): OYNA'da mod klasöründeki jar'lar, profile eşitlenmeden önce Modrinth'te SHA-512 ile aranır. Modrinth'in tanımadığı jar için kendi tarayıcınızda VirusTotal ile kontrol edilip edilmeyeceği sorulur. **Evet** SHA-256'yı yerelde hesaplar, `https://www.virustotal.com/gui/file/<sha256>` adresini açar ve **Modu Onayla** ya da **Devre Dışı Bırak** seçilene kadar modu bekletir (`photonpulse/mods/.hold/`, oyuna eklenmez); **Hayır** `launcher.json`'a kaydedilir (`askVirusTotal`); **Şimdi Değil** yalnızca bu oturumda soruyu atlar
- **PvP HUD modülleri** (1.21.7 HybridEngine profili): Oyna sayfasında dört kutucuk: **FPS Sayacı**, **CPS Sayacı** (sol / sağ tık), **Ping Göstergesi** (saniyede bir gerçek oyun içi ping/pong gidiş-dönüş süresi, yanıt yoksa tab listesindeki değer) ve **Akıcı Optik Zoom** (varsayılan `C` tuşuna basılı tut; `launcher.json` içinde `zoomKey` / `zoomFactor`; fare tekerleği yakınlığı değiştirir, fare hassasiyeti yakınlığa göre düşer). Seçimler `launcher.json`'a kaydedilir ve OYNA'da `hybridengine.properties` dosyasına (`hud.*`) yazılır. İşaretsiz modülün mixin'i hiç uygulanmaz, sınıfları yüklenmez: oyunda maliyeti sıfırdır
- **Modrinth mağaza ve güncelleyici** (Modlar > Mağaza): herkese açık Modrinth API ile seçili Minecraft sürümüne ve yükleyiciye uygun canlı arama, SHA-512 doğrulamasıyla ve gerekli bağımlılıklarla birlikte `<.minecraft>/photonpulse/mods` klasörüne tek tıkla kurulum, kurulu modlar için tek tıkla güncelleme denetimi (eski jar'lar `photonpulse/mods/.ppl_old/` klasöründe saklanır)
- **Modern arayüz (v3.6)**: Obsidian Dark zemin üzerinde yarı saydam cam kartlar, 1 px kenarlıklar ve katmanlı yumuşak gölgelerle emojisiz tasarım. Tüm ikonlar launcher'ın çizdiği vektör şekillerdir (ikon yazı tipi ya da resim yok). Sekmeler arasında yumuşak ease-out geçişler, hover parlaması ve OYNA butonunda ışık geçişi. Beş bölüm: Ana Ekran, Modlar, Görünüm, Arkadaşlar, Ayarlar (Genel, Hesaplar, Performans). Vurgu rengi Photon Mavi, Zümrüt, Yakut ya da Mor (`launcher.json` `accent`). Oyun açıkken launcher hiç çizim yapmaz ve animasyonları durur (isteğe bağlı olarak simge durumuna küçülür, `minimizeOnPlay`); boşta da artık sürekli çizmez, yalnızca bir şey değişince çizer
- **Akıllı çökme doktoru**: oyun sıfır dışı kodla kapanınca launcher bu çalışmanın çökme raporunu, `latest.log`'u ve oyun çıktısını okur; nedeni bulur (eksik ya da yanlış bağımlılık, uyumsuz mod, yanlış Minecraft sürümü, çift mod, mixin hatası, bellek, Java sürümü, ekran kartı sürücüsü) ve seçili dilde sade bir özetle tek tıklık çözümler sunar: sorunlu modu `photonpulse/mods/.disabled_by_ppl/` klasörüne taşı (Modlar sayfasından geri alınır), eksik bağımlılığı Modrinth'ten kur ya da belleği değiştir
- **Arkadaşlar ve modsuz LAN paylaşımı (v3.4)**: *Arkadaşlar* sekmesi. Arkadaş tek kullanımlık **18 haneli davet kodu** (`[A-Za-z0-9]`, 62^18 olasılık, `BCryptGenRandom` / `/dev/urandom` ile üretilir, `Ab3xYz-Q9kLmN-7pRsTu` biçiminde gösterilir, 24 saat geçerlidir, sunucuya yalnızca SHA-256 özeti gider) ya da **PhotonChat adresi** (`KOD@sunucu`) ile eklenir. Arkadaş listesi yalnızca şifreli `accounts.bin` içinde tutulur. Davet kodları, arkadaşlık istekleri ve dünya bildirimleri için arkadaş sunucusu gerekir (`launcher.json` `friendHub`, yalnızca https; uçlar `docs/friend-hub-api.md`, hazır küçük sunucu `server/`)
- **Modsuz evrensel LAN dünyası paylaşımı, 1.8'den en yeni sürüme**: oyunda *Yerel Ağda Paylaş* denince launcher dünyayı bulur (224.0.2.60:4445 LAN duyurusu), modemde portu **UPnP** ile açar (olmazsa NAT-PMP) ve herkesin herhangi bir launcher'da *Çok Oyunculu > Doğrudan Bağlan*'a yapıştırabileceği `genel-IP:port` davet adresini verir. Relay sunucusu yok: oyun oyuncularla doğrudan konuşur, launcher yalnızca modem eşlemesini yeniler ve dünya kapanınca siler. **CGNAT** arkasında ya da UPnP kapalıyken çalışmaz; launcher bunu açıkça söyler ve elle yönlendirilmiş adres girmeye izin verir. Adres genel IP'ni içerir, yalnızca güvendiğin kişilerle paylaş. PPL kullanan arkadaşlarda **Katıl** butonu doğru sürümü açıp doğrudan bağlanır (`--quickPlayMultiplayer`; PPL kendisi 1.21.7 ve sonrasını kurar)
- **Hesaplar** `<.minecraft>/photonpulse/accounts.bin` dosyasında şifreli saklanır (Windows DPAPI, Linux ChaCha20-Poly1305), beş tür:
  - *Şifresiz* (yalnızca ad)
  - *Şifreli* (ad + yerel şifre, PBKDF2-HMAC-SHA256 özeti olarak)
  - *Mail* (e-posta + ad + yerel şifre; e-posta gönderilmez)
  - *Microsoft* (cihaz kodu ile Xbox Live ve Minecraft hizmetleri girişi; `launcher.json` içinde `msClientId` olarak bir Azure uygulama kimliği gerekir)
  - *PhotonChat* (launcher'ı bir PhotonChat hesabına bağlar: `KOD@https://sunucu` adresine istek gönder, uygulamada onayla, uygulamanın gösterdiği kodu gir)
- **Oyun içi hesap değiştirme** ana menüde (1.21.7 HybridEngine profili)
- **Görünüm stüdyosu (skin ve pelerin)**: bilgisayardan `.png` skin yükle, herhangi bir oyuncunun güncel skinini adıyla ara (Mojang), skinleri yerel kütüphanede sakla (`<.minecraft>/photonpulse/skins`), özgün bir PPL pelerini seç ve ikisini 2B ya da 3B önizle. Tüm hesap türleriyle çalışır
- **İmzalı doku**: *Microsoft* hesapları skini doğrudan Mojang hesabına yükler (her sunucuda ve her launcher'da görünür). Her hesap türünde launcher skini MineSkin üzerinden Mojang imzalı dokuya dönüştürebilir (anahtar gerekmez; isteğe bağlı `launcher.json` `mineskinKey`; *unlisted* gönderilir ve skin başına önbelleğe alınır). **SkinsRestorer** olan sunucularda (çoğu Aternos/offline sunucu) HybridEngine modu bunu `/skin url` ile bir kez uygular, o sunucudaki herkes görür. Sınırlar: şifresiz hesaplar online-mode sunucularda ya da skin eklentisi olmayan offline sunucularda özel skin gösteremez; pelerinler imzalanamaz (PPL pelerinlerini yalnızca HybridEngine kullanan oyuncular görür)
- **Launcher dili**: kaynak dil Türkçe; diğer Latin, Kiril ve Yunan alfabeli diller seçildiğinde Google Çeviri ile bir kez çevrilir ve `<gameDir>/hybridengine/language/<kod>.bin` olarak saklanır
- Launcher ve native motor için Windows ve Linux derlemeleri

### Benchmark sonuçları

GTX 1660 Ti Mobile dizüstü bilgisayarda test edilmiştir:

| Senaryo | FPS |
|---------|-----|
| Başlangıç | 380 |
| Normal dünya / düz dünya | 1.531 |
| Ultra Benchmark modu (sentetik) | 32.199 ortalama / 34.042 zirve |

Sonuçlar donanıma, çözünürlüğe ve ayarlara göre değişir. Ultra Benchmark değeri sentetik bir testin döngü FPS'idir: ekrana gitmeyen karelerde GUI, ekran kopyası, hedef temizlikleri ve dünya geçişinin tamamı atlanır, yani bu kareler hiçbir şey çizmez (yukarıdaki özellik listesine bakın).

### Kaynaktan derleme

Gereksinimler, üçüncü parti kaynaklar ve derleme komutları için yukarıdaki İngilizce [Building from source](#building-from-source) bölümüne bakın.

### Lisans

Bu proje **GNU Affero General Public License v3.0** (`AGPL-3.0`) ile lisanslanmıştır. Ayrıntılar için [LICENSE](LICENSE) dosyasına bakın.

Bu yazılımı değiştiren ya da değiştirilmiş bir sürümünü ağ üzerinden kullanıcılara sunan herkes, kaynak kodunun tamamını aynı lisansla açık tutmak zorundadır.

Üçüncü parti bileşenler kendi lisanslarını korur. Paketteki modlar bu repoya dahil değildir ve kendi geliştiricilerine aittir.

Minecraft, Mojang Studios'un ticari markasıdır. Bu proje Mojang Studios veya Microsoft ile bağlantılı değildir ve onlar tarafından onaylanmamıştır.
