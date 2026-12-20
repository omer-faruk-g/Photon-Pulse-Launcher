cmake_minimum_required(VERSION 3.20)
project(hybrid_launcher LANGUAGES C CXX)

# HybridLauncher: GLFW 3.4 + Dear ImGui 1.91.9 + stb (third_party/, sabit sürümler).
# Windows: tools/build_launcher.ps1 (llvm-mingw clang) -> HybridLauncher.exe (statik, ek DLL yok)
# Linux:   tools/build_launcher.sh (g++, X11 başlıkları gerekir) -> HybridLauncher
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(TP "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")

set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
if(UNIX AND NOT APPLE)
  set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)  # X11 (Wayland oturumunda XWayland ile çalışır)
endif()
add_subdirectory("${TP}/glfw" glfw EXCLUDE_FROM_ALL)

set(IMGUI "${TP}/imgui")
add_library(imgui STATIC
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/backends/imgui_impl_glfw.cpp ${IMGUI}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends)
target_link_libraries(imgui PUBLIC glfw)
target_compile_definitions(imgui PUBLIC GLFW_INCLUDE_NONE)  # GL/gl.h gerekmesin (GL çağrıları ImGui yükleyicisinden)
if(UNIX AND NOT APPLE)
  # glibc tabanı libengine.so ile aynı kalsın (2.38): ImGui matematik sembolleri eski sürüm etiketine (glibc_compat.h).
  target_compile_options(imgui PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/src/glibc_compat.h")
endif()

set(SRC src/main.cpp src/json.cpp src/launch.cpp src/perf_args.cpp src/modpack.cpp src/platform.cpp src/props.cpp src/sha256.cpp src/skin.cpp
  src/bgwatch.cpp src/viaproto.cpp src/ui.cpp src/net.cpp src/vault.cpp
  src/app.cpp src/page_play.cpp src/page_perf.cpp src/versions.cpp src/natives.cpp src/modscan.cpp src/page_mods.cpp
  src/accounts.cpp src/page_accounts.cpp src/i18n.cpp src/sha512.cpp src/vtscan.cpp
  src/modstore.cpp src/crashdoc.cpp src/page_store.cpp src/page_crash.cpp src/page_hud.cpp
  src/invite.cpp src/sockutil.cpp src/lanwatch.cpp src/upnp.cpp src/lanshare.cpp src/friends.cpp src/page_friends.cpp
  src/wsclient.cpp src/relay.cpp
  src/skinlib.cpp src/skinnet.cpp src/page_look.cpp
  src/ui_theme.cpp src/ui_icons.cpp src/ui_fx.cpp src/ui_shell.cpp
  src/ui_palette.cpp src/ui_backdrop.cpp src/ui_welcome.cpp src/page_theme.cpp src/ui_chart.cpp
  src/category.cpp src/engine_inst.cpp src/ui_catbar.cpp src/quickplay.cpp src/page_quick.cpp
  src/benchcard.cpp src/benchwatch.cpp src/page_analysis.cpp src/mrpack.cpp
  src/catalog.cpp src/catalog_install.cpp src/catalog_pack.cpp src/page_market.cpp src/ui_packwiz.cpp
  src/gfx_select.cpp src/gfx_probe.cpp src/gfx_apply.cpp src/secure.cpp
  src/guard.cpp src/quarantine.cpp src/page_guard.cpp src/page_lan.cpp src/ui_hero.cpp src/ui_sidepanel.cpp src/gfx_profile.cpp src/page_profile.cpp
  src/updater.cpp src/page_update.cpp
  src/music_core.cpp src/music.cpp src/miniaudio_impl.c src/media.cpp src/music_link.cpp src/page_music.cpp src/spotify.cpp
  src/zipread.cpp src/loader_forge.cpp src/modpack_import.cpp src/ui_import.cpp
  src/packstore.cpp src/page_packs.cpp src/ms_loopback.cpp src/discord_rpc.cpp
  src/worlds.cpp src/page_media.cpp
  src/modhunt.cpp src/page_hunt.cpp src/handoff.cpp src/page_handoff.cpp "${TP}/QR-Code-generator/cpp/qrcodegen.cpp")
# v5.0: Vulkan yoklaması native motorla aynı kod (loader dinamik yüklenir, Vulkan bağlantı bağımlılığı yok).
set(GFX_NATIVE ../native/src/gfx/vk_loader.cpp ../native/src/gfx/vk_backend.cpp ../native/src/gfx/gl_backend.cpp
  ../native/src/gfx/backend_router.cpp)
list(APPEND SRC ${GFX_NATIVE})
if(WIN32)
  list(APPEND SRC src/launcher.rc)
endif()

# Dil tablosu: kaynaklardaki T("...") metinleri her derlemede toplanır (değişmediyse dosyaya dokunulmaz).
set(I18N_INC "${CMAKE_CURRENT_BINARY_DIR}/gen/i18n_strings.inc")
set(I18N_GEN ${CMAKE_COMMAND} -DSRC_DIR=${CMAKE_CURRENT_SOURCE_DIR}/src -DOUT=${I18N_INC}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_i18n.cmake)
execute_process(COMMAND ${I18N_GEN})
# v7.4: elle gözden geçirilmiş çeviriler (launcher/i18n/*.po, topluluk çevirisi) gömülür.
set(I18N_PO_INC "${CMAKE_CURRENT_BINARY_DIR}/gen/i18n_po.inc")
set(I18N_PO_GEN ${CMAKE_COMMAND} -DPO_DIR=${CMAKE_CURRENT_SOURCE_DIR}/i18n -DOUT=${I18N_PO_INC}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_po.cmake)
execute_process(COMMAND ${I18N_PO_GEN})
add_custom_target(i18n_gen COMMAND ${I18N_GEN} COMMAND ${I18N_PO_GEN} BYPRODUCTS ${I18N_INC} ${I18N_PO_INC} VERBATIM)

add_executable(HybridLauncher WIN32 ${SRC})
# v7.4: PPL'in kendi uygulama kimlikleri derlemeye gömülür (gizli değildir: istemci kimlikleri her launcher'da açıktır).
# CI depo değişkenlerinden verir: -DPPL_MS_CLIENT_ID=... -DPPL_CF_API_KEY=... -DPPL_DISCORD_APP_ID=...
# Boşsa: Microsoft girişi kullanıcının kendi kimliğini ister, CurseForge anahtar ister, Discord durumu kapalıdır.
set(PPL_MS_CLIENT_ID "$ENV{PPL_MS_CLIENT_ID}" CACHE STRING "Microsoft (Azure) uygulama kimliği")
set(PPL_CF_API_KEY "$ENV{PPL_CF_API_KEY}" CACHE STRING "CurseForge API anahtarı")
set(PPL_DISCORD_APP_ID "$ENV{PPL_DISCORD_APP_ID}" CACHE STRING "Discord uygulama kimliği")
foreach(v PPL_MS_CLIENT_ID PPL_CF_API_KEY PPL_DISCORD_APP_ID)
  if(${v})
    if(NOT ${v} MATCHES "^[A-Za-z0-9$._-]+$")
      message(FATAL_ERROR "${v} gecersiz karakter iceriyor")
    endif()
    target_compile_definitions(HybridLauncher PRIVATE ${v}="${${v}}")
  endif()
endforeach()
add_dependencies(HybridLauncher i18n_gen)
target_include_directories(HybridLauncher PRIVATE src "${TP}/stb" "${TP}/miniaudio" "${TP}/QR-Code-generator/cpp" "${CMAKE_CURRENT_BINARY_DIR}/gen")
# v7.3 miniaudio: üçüncü taraf C kodu, uyarıları launcher'ın -Wall çıktısını kirletmesin.
set_source_files_properties(src/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
target_compile_options(HybridLauncher PRIVATE -O2 -Wall -Wextra)
target_link_libraries(HybridLauncher PRIVATE imgui)
if(WIN32)
  target_link_options(HybridLauncher PRIVATE -static -s)
  target_link_libraries(HybridLauncher PRIVATE shell32 winhttp crypt32 bcrypt ws2_32 iphlpapi advapi32 comdlg32)  # bekçi, HTTPS, DPAPI, RNG, LAN
elseif(APPLE)
  # v7.0 macOS: GLFW Cocoa arka ucu (Cocoa, IOKit, CoreFoundation glfw hedefinden gelir). libc++ sistemde.
  # Universal paket tools/build_launcher_macos.sh ile: her mimari ayrı derlenir, lipo ile birleşir, .app oluşur.
  target_link_options(HybridLauncher PRIVATE -Wl,-dead_strip)
  target_link_libraries(HybridLauncher PRIVATE ${CMAKE_DL_LIBS} "-framework OpenGL" "-framework CoreAudio" "-framework AudioToolbox")  # v7.3 müzik
else()
  target_link_options(HybridLauncher PRIVATE -static-libstdc++ -static-libgcc -s)
  target_link_libraries(HybridLauncher PRIVATE ${CMAKE_DL_LIBS})  # v5.0 Vulkan loader (dlopen)
  find_package(Threads REQUIRED)
  target_link_libraries(HybridLauncher PRIVATE Threads::Threads m)  # v7.3 müzik thread'leri, miniaudio
endif()

# Birim testi (pencere/GL yok): ViaFabricPlus settings.json düzenlemesi.
add_executable(viaproto_test tests/viaproto_test.cpp src/viaproto.cpp src/platform.cpp)
target_include_directories(viaproto_test PRIVATE src)
target_compile_options(viaproto_test PRIVATE -O2 -Wall -Wextra)

# Birim testi: kripto test vektörleri (RFC 8439, SHA-1, PBKDF2) + vault gidiş-dönüş + hesap deposu + dil önbelleği.
add_executable(crypto_test tests/crypto_test.cpp src/sha256.cpp src/vault.cpp src/platform.cpp src/accounts.cpp
  src/json.cpp src/net.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/i18n.cpp src/versions.cpp)
add_dependencies(crypto_test i18n_gen)
target_include_directories(crypto_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(crypto_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(crypto_test PRIVATE crypt32 bcrypt shell32 winhttp)
else()
  target_link_libraries(crypto_test PRIVATE dl)
endif()

# Birim testi: mod tarayıcısı (Fabric sürüm koşulları, sürüm seçimi, bağımlılık değerlendirmesi).
add_executable(modscan_test tests/modscan_test.cpp src/modscan.cpp src/versions.cpp src/json.cpp src/net.cpp
  src/sha256.cpp src/platform.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp)
target_include_directories(modscan_test PRIVATE src "${TP}/stb")
target_compile_options(modscan_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(modscan_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(modscan_test PRIVATE dl)
endif()

# Birim testi (ağ yok): v3.2 VirusTotal köprüsü — SHA-512 vektörleri, Modrinth istek/yanıtı, tarama, bekletme/onay/devre dışı.
add_executable(vtscan_test tests/vtscan_test.cpp src/vtscan.cpp src/sha512.cpp src/sha256.cpp src/json.cpp src/net.cpp
  src/platform.cpp)
target_include_directories(vtscan_test PRIVATE src)
target_compile_options(vtscan_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(vtscan_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(vtscan_test PRIVATE dl)
endif()

# Birim testi (ağ yok): v3.3 Modrinth mağaza — arama/sürüm URL'leri, sürüm seçimi, SHA-512 doğrulamalı kurulum,
# bağımlılık zinciri (döngü dahil), güncelleme eşlemesi (sahte Modrinth).
add_executable(modstore_test tests/modstore_test.cpp src/modstore.cpp src/modscan.cpp src/versions.cpp src/sha512.cpp
  src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp)
target_include_directories(modstore_test PRIVATE src "${TP}/stb")
target_compile_options(modstore_test PRIVATE -O2 -Wall -Wextra)

# Birim testi (ağ yok): v3.3 çökme doktoru — gerçek biçimli Fabric/Minecraft/JVM çıktılarında imza tanıma,
# kaynak seçimi ve .disabled_by_ppl taşımaları; launcher.json HUD alanları gidiş-dönüş.
add_executable(crashdoc_test tests/crashdoc_test.cpp src/crashdoc.cpp src/modscan.cpp src/versions.cpp src/sha256.cpp
  src/json.cpp src/net.cpp src/platform.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp)
target_include_directories(crashdoc_test PRIVATE src "${TP}/stb")
target_compile_options(crashdoc_test PRIVATE -O2 -Wall -Wextra)
foreach(t modstore_test crashdoc_test)
  if(WIN32)
    target_link_libraries(${t} PRIVATE shell32 winhttp)
  else()
    target_link_libraries(${t} PRIVATE dl)
  endif()
endforeach()
# v7.7 Dünya Devri: QR adresi, gerçek sunucu (127.0.0.1) ile gönderme/alma, içe aktarma.
add_executable(handoff_test tests/handoff_test.cpp src/handoff.cpp src/worlds.cpp src/zipread.cpp src/mrpack.cpp src/sockutil.cpp
  src/vault.cpp src/secure.cpp src/versions.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/sha256.cpp
  src/sha512.cpp src/json.cpp src/net.cpp src/platform.cpp)
target_include_directories(handoff_test PRIVATE src "${TP}/stb")
target_compile_options(handoff_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(handoff_test PRIVATE shell32 winhttp crypt32 bcrypt ws2_32 iphlpapi)
else()
  target_link_libraries(handoff_test PRIVATE dl pthread)
endif()
# v7.7 Mod Avcısı: ikiye bölme mantığı + gerçek klasörde taşıma (ağ yok).
add_executable(modhunt_test tests/modhunt_test.cpp src/modhunt.cpp src/json.cpp src/platform.cpp)
target_include_directories(modhunt_test PRIVATE src)
target_compile_options(modhunt_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(modhunt_test PRIVATE shell32)
endif()
# Birim testi (ağ yok): v3.4 davet kodu (biçim, dağılım, reddetme örneklemesi), LAN duyurusu, UPnP ayrıştırıcıları,
# arkadaş deposu (accounts.bin gidiş-dönüş, eski dosya uyumu) ve sunucu yanıtı ayrıştırma.
add_executable(social_test tests/social_test.cpp src/invite.cpp src/sockutil.cpp src/lanwatch.cpp src/upnp.cpp
  src/lanshare.cpp src/relay.cpp src/wsclient.cpp src/friends.cpp src/skinlib.cpp src/accounts.cpp src/vault.cpp src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp
  src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/i18n.cpp src/versions.cpp)
add_dependencies(social_test i18n_gen)
target_include_directories(social_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(social_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(social_test PRIVATE crypt32 bcrypt shell32 winhttp ws2_32 iphlpapi)
else()
  target_link_libraries(social_test PRIVATE dl pthread)
endif()

# v7.8 PPL Röle: birim testleri (ağ yok) ve argümanla verilen yerel röleye karşı uçtan uca test (relay/, wrangler dev).
# Test POSIX soket çağrıları kullanır; Windows'ta röle istemcisi launcher derlemesiyle denetlenir.
if(NOT WIN32)
  add_executable(relay_test tests/relay_test.cpp src/relay.cpp src/wsclient.cpp src/sockutil.cpp src/vault.cpp src/sha256.cpp
    src/json.cpp src/net.cpp src/platform.cpp src/secure.cpp)
  target_include_directories(relay_test PRIVATE src)
  target_compile_options(relay_test PRIVATE -O2 -Wall -Wextra)
  target_link_libraries(relay_test PRIVATE dl pthread)
endif()

# Uçtan uca test (ağ: yalnızca yerel PPL Hub, server/): tools/test_hub.sh çalıştırır.
add_executable(hub_e2e tests/hub_e2e.cpp src/friends.cpp src/skinlib.cpp src/invite.cpp src/accounts.cpp src/vault.cpp src/sha256.cpp
  src/json.cpp src/net.cpp src/platform.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/i18n.cpp src/versions.cpp)
add_dependencies(hub_e2e i18n_gen)
target_include_directories(hub_e2e PRIVATE src "${TP}/stb" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(hub_e2e PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(hub_e2e PRIVATE crypt32 bcrypt shell32 winhttp)
else()
  target_link_libraries(hub_e2e PRIVATE dl)
endif()

# Birim testi (ağ yok): v3.5 Görünüm — base64, Mojang textures, MineSkin yanıtı, multipart, kütüphane, PPL pelerinleri.
add_executable(skinlib_test tests/skinlib_test.cpp src/skinlib.cpp src/sha256.cpp src/json.cpp src/platform.cpp)
target_include_directories(skinlib_test PRIVATE src)
target_compile_options(skinlib_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(skinlib_test PRIVATE shell32)
endif()

# Birim testi (pencere yok): v3.6 — arayüz metinlerinde emoji yok + oyun süreci izleyicisi (çizim duraklatma/uyanma).
# v6.1: üretilen dosyalar için veri klasörü (data_dir) ve eski dosyaların taşınması
add_executable(datadir_test tests/datadir_test.cpp src/platform.cpp)
target_include_directories(datadir_test PRIVATE src)
target_compile_options(datadir_test PRIVATE -O2 -Wall -Wextra)

add_executable(ui_test tests/ui_test.cpp src/platform.cpp)
add_dependencies(ui_test i18n_gen)
target_include_directories(ui_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_definitions(ui_test PRIVATE LAUNCHER_SRC="${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(ui_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(ui_test PRIVATE shell32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(ui_test PRIVATE Threads::Threads)
endif()

# Birim testi (pencere/GPU yok): v5.1 görsel kimlik — kontrast, launcher.json göçü, zemin pikselleri, kare süresi
# serisi, duraklatılmışken sıfır kare (ImGui bağlamı, arka uç yok) ve T() metinlerinde ';' yok.
add_executable(theme_test tests/theme_test.cpp src/ui_palette.cpp src/ui_theme.cpp src/ui_fx.cpp src/ui_icons.cpp
  src/benchcard.cpp src/i18n.cpp src/quickplay.cpp src/category.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/versions.cpp
  src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp)
add_dependencies(theme_test i18n_gen)
target_include_directories(theme_test PRIVATE src "${TP}/stb" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_definitions(theme_test PRIVATE LAUNCHER_SRC="${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(theme_test PRIVATE -O2 -Wall -Wextra)
target_link_libraries(theme_test PRIVATE imgui)
if(WIN32)
  target_link_libraries(theme_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(theme_test PRIVATE dl)
endif()

# Birim testi (ağ yok): v4.0 kategoriler — göç, geçiş, launcher.json gidiş-dönüşü, HybridEngine jar eşitlemesi.
add_executable(category_test tests/category_test.cpp src/quickplay.cpp src/category.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/versions.cpp
  src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp)
target_include_directories(category_test PRIVATE src)
target_compile_options(category_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(category_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(category_test PRIVATE dl)
endif()

# Birim testi (ağ/GPU yok): v4.0 benchmark kartı — mod JSON'u, yazılımsal PNG kart, dosya taraması.
add_executable(benchcard_test tests/benchcard_test.cpp src/benchcard.cpp src/i18n.cpp src/json.cpp src/net.cpp src/platform.cpp
  src/sha256.cpp)
add_dependencies(benchcard_test i18n_gen)
target_include_directories(benchcard_test PRIVATE src "${TP}/stb" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(benchcard_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(benchcard_test PRIVATE shell32 winhttp advapi32)
else()
  target_link_libraries(benchcard_test PRIVATE dl)
endif()

# Birim testi (ağ/GPU gerekmez): v5.0 grafik arka ucu — tercih/sürüm/yoklama tablosu, options.txt, VulkanMod tanıma,
# --gfx-probe alt süreci (test ikilisi kendini çalıştırır; Vulkan varsa gerçek sürücü yoklanır).
add_executable(gfx_select_test tests/gfx_select_test.cpp src/gfx_select.cpp src/gfx_probe.cpp ${GFX_NATIVE} src/mrpack.cpp
  src/modscan.cpp src/category.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/versions.cpp src/sha256.cpp src/sha512.cpp
  src/json.cpp src/net.cpp src/platform.cpp src/props.cpp src/i18n.cpp)
add_dependencies(gfx_select_test i18n_gen)
target_include_directories(gfx_select_test PRIVATE src "${TP}/stb" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(gfx_select_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(gfx_select_test PRIVATE shell32 winhttp advapi32)
else()
  target_link_libraries(gfx_select_test PRIVATE dl)
endif()

# v6.3 birim testleri: donanım profili önerisi; PPL Guard rapor birleştirme + karantina döngüsü.
add_executable(gfx_profile_test tests/gfx_profile_test.cpp src/gfx_profile.cpp)
target_include_directories(gfx_profile_test PRIVATE src)
target_compile_options(gfx_profile_test PRIVATE -O2 -Wall -Wextra)
add_executable(guard_test tests/guard_test.cpp src/guard.cpp src/quarantine.cpp src/json.cpp src/platform.cpp src/sha256.cpp)
add_dependencies(guard_test i18n_gen)
target_include_directories(guard_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(guard_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(guard_test PRIVATE shell32 advapi32)
else()
  target_link_libraries(guard_test PRIVATE dl pthread)
endif()

# Birim testi (ağ yok, sahte Modrinth): v4.0 .mrpack dışa aktarma — zip yazıcı, sürüm profili, index, overrides.
add_executable(mrpack_test tests/mrpack_test.cpp src/mrpack.cpp src/category.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/versions.cpp
  src/sha256.cpp src/sha512.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp)
target_include_directories(mrpack_test PRIVATE src)
target_compile_options(mrpack_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(mrpack_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(mrpack_test PRIVATE dl)
endif()

# Birim testi (ağ yok, sahte GitHub ve Modrinth): v4.1 Katalog Pazarı — biçim ve adres kuralları, manifest, index yedeği,
# filtre, gönderim kodu, dört denetimli indirme, kategori oluşturma ve "Katalog için Paketle" taraması.
add_executable(catalog_test tests/catalog_test.cpp src/catalog.cpp src/catalog_install.cpp src/catalog_pack.cpp src/category.cpp
  src/launch.cpp src/perf_args.cpp src/versions.cpp src/engine_inst.cpp src/i18n.cpp src/sha256.cpp src/sha512.cpp src/json.cpp src/net.cpp
  src/platform.cpp src/props.cpp)
add_dependencies(catalog_test i18n_gen)
target_include_directories(catalog_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(catalog_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(catalog_test PRIVATE shell32 winhttp advapi32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(catalog_test PRIVATE dl Threads::Threads)
endif()

# Birim testi (ağ yok): v6.2 güvenlik duvarları — yol aşımı / Zip Slip, aygıt adları, adres ve yönlendirme politikası,
# JVM bayrağı ve kısa komut süzgeci, günlük maskesi, sahte özetli katalog indirmesi, zip bombası.
add_executable(security_test tests/security_test.cpp src/catalog.cpp src/catalog_install.cpp src/catalog_pack.cpp src/category.cpp
  src/launch.cpp src/perf_args.cpp src/versions.cpp src/engine_inst.cpp src/i18n.cpp src/sha256.cpp src/sha512.cpp src/json.cpp src/net.cpp
  src/platform.cpp src/props.cpp src/modpack.cpp src/modscan.cpp src/sockutil.cpp src/upnp.cpp)
add_dependencies(security_test i18n_gen)
target_include_directories(security_test PRIVATE src "${TP}/stb" "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(security_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(security_test PRIVATE shell32 winhttp advapi32 ws2_32 iphlpapi)
else()
  target_link_libraries(security_test PRIVATE dl Threads::Threads)
endif()

# v7.1: HTTP Range ile kaldığı yerden indirme (yerel 127.0.0.1 mini sunucu; Windows'ta atlanır).
add_executable(range_test tests/range_test.cpp src/net.cpp src/secure.cpp src/platform.cpp src/sha256.cpp src/json.cpp src/i18n.cpp)
add_dependencies(range_test i18n_gen)
target_include_directories(range_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(range_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(range_test PRIVATE shell32 winhttp advapi32)
else()
  target_link_libraries(range_test PRIVATE dl Threads::Threads)
endif()

# Birim testi (ağ yok, sahte ağ): v6.5 otomatik güncelleme.
add_executable(updater_test tests/updater_test.cpp src/updater.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/category.cpp
  src/versions.cpp src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp)
target_include_directories(updater_test PRIVATE src "${TP}/stb")
target_compile_options(updater_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(updater_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(updater_test PRIVATE dl Threads::Threads)
endif()

# Birim testi (Mac gerekmez): v7.0 macOS yolları, mimari, Mojang kuralları, Java platformu, güncelleme bildirimi.
add_executable(macos_test tests/macos_test.cpp src/updater.cpp src/engine_inst.cpp src/launch.cpp src/perf_args.cpp src/category.cpp
  src/versions.cpp src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp src/gfx_profile.cpp)
target_include_directories(macos_test PRIVATE src "${TP}/stb")
target_compile_options(macos_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(macos_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(macos_test PRIVATE dl Threads::Threads)
endif()

# Birim testi (ağ yok): v7.2 tüm Minecraft sürümleri — liste/süzgeç, Fabric/saf karar, eski natives ve sanal assetler,
# eski sürümün başlatma komutu.
add_executable(versions_test tests/versions_test.cpp src/versions.cpp src/natives.cpp src/launch.cpp src/perf_args.cpp
  src/category.cpp src/sha256.cpp src/json.cpp src/net.cpp src/platform.cpp src/props.cpp)
target_include_directories(versions_test PRIVATE src "${TP}/stb")
target_compile_options(versions_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(versions_test PRIVATE shell32 winhttp)
else()
  target_link_libraries(versions_test PRIVATE dl Threads::Threads)
endif()

# Birim testi (gerçek ses kartı yok, "null" aygıt): v7.3 Müzik Merkezi — istasyon listesi, ICY ayırıcı, bayt kuyruğu,
# ses eğrisi; ayrıca yerel bir HTTP akışı (tools/music_test_server.py) ve MP3 dosyası verilirse uçtan uca çalma.
add_executable(music_test tests/music_test.cpp src/music_core.cpp src/music.cpp src/miniaudio_impl.c src/json.cpp src/net.cpp
  src/platform.cpp src/sha256.cpp src/media.cpp src/music_link.cpp src/sockutil.cpp src/vault.cpp)
target_include_directories(music_test PRIVATE src "${TP}/miniaudio")
target_compile_options(music_test PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-O2 -Wall -Wextra>)
if(WIN32)
  target_link_libraries(music_test PRIVATE shell32 winhttp crypt32 bcrypt ws2_32 iphlpapi advapi32)
elseif(APPLE)
  target_link_libraries(music_test PRIVATE dl Threads::Threads "-framework CoreAudio" "-framework AudioToolbox")
else()
  find_package(Threads REQUIRED)
  target_link_libraries(music_test PRIVATE dl Threads::Threads m)
endif()

# Birim + uçtan uca test: v7.6 Spotify Connect (ayrıştırıcılar, istek kurucu; port verilirse tools/spotify_fake_server.py
# ile PKCE girişi, yenileme, komutlar, şifreli saklama).
add_executable(spotify_test tests/spotify_test.cpp src/spotify.cpp src/json.cpp src/net.cpp src/platform.cpp
  src/sha256.cpp src/sockutil.cpp src/vault.cpp)
target_include_directories(spotify_test PRIVATE src)
target_compile_options(spotify_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(spotify_test PRIVATE shell32 winhttp crypt32 bcrypt ws2_32 iphlpapi advapi32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(spotify_test PRIVATE dl Threads::Threads)
endif()

# v6.2: secure.cpp (yol/adres/komut denetimleri, günlük maskesi) her test hedefinde.
foreach(t modscan_test crashdoc_test)  # modscan bağımlılık indirmesi artık SHA-512 de doğrular
  target_sources(${t} PRIVATE src/sha512.cpp)
endforeach()
foreach(t viaproto_test crypto_test modscan_test vtscan_test modstore_test crashdoc_test social_test hub_e2e skinlib_test
          datadir_test ui_test theme_test category_test benchcard_test gfx_select_test mrpack_test catalog_test security_test
          guard_test updater_test macos_test versions_test music_test spotify_test)
  target_sources(${t} PRIVATE src/secure.cpp)
endforeach()

# Birim testi (ağ yok): v7.4 modpack içe aktarma (.mrpack, CurseForge, Prism, instance taşıma) + Forge/NeoForge seçicileri.
add_executable(import_test tests/import_test.cpp src/modpack_import.cpp src/packstore.cpp src/zipread.cpp src/loader_forge.cpp src/mrpack.cpp
  src/versions.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/sha256.cpp src/sha512.cpp src/secure.cpp
  src/json.cpp src/net.cpp src/platform.cpp)
target_include_directories(import_test PRIVATE src "${TP}/stb")
target_compile_options(import_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(import_test PRIVATE shell32 winhttp crypt32 bcrypt)
else()
  target_link_libraries(import_test PRIVATE dl pthread)
endif()

# Birim testi (ağ yok): v7.4 dünya yöneticisi + ekran görüntüsü listesi + Discord IPC (sahte soket).
add_executable(extras_test tests/extras_test.cpp src/worlds.cpp src/zipread.cpp src/mrpack.cpp src/discord_rpc.cpp src/secure.cpp
  src/versions.cpp src/launch.cpp src/perf_args.cpp src/category.cpp src/props.cpp src/sha256.cpp src/sha512.cpp src/json.cpp
  src/net.cpp src/platform.cpp)
target_include_directories(extras_test PRIVATE src "${TP}/stb")
target_compile_options(extras_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(extras_test PRIVATE shell32 winhttp crypt32 bcrypt)
else()
  target_link_libraries(extras_test PRIVATE dl pthread)
endif()
