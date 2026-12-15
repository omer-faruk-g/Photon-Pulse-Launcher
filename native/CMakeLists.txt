cmake_minimum_required(VERSION 3.20)
project(hybrid_engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# JNI başlıkları: JAVA_HOME'dan (JVM'e link gerekmez, sadece başlık). Linux'ta (WSL) -DJNI_INCLUDE=<jdk>/include
# ile Windows JDK'nın jni.h'si verilebilir; platform başlığı jni_linux/jni_md.h.
if(ANDROID)
  set(JNI_BASE "")  # NDK sysroot'u jni.h'yi zaten içerir
elseif(DEFINED JNI_INCLUDE)
  set(JNI_BASE "${JNI_INCLUDE}")
elseif(DEFINED ENV{JAVA_HOME})
  file(TO_CMAKE_PATH "$ENV{JAVA_HOME}" JAVA_HOME_DIR)
  set(JNI_BASE "${JAVA_HOME_DIR}/include")
else()
  message(FATAL_ERROR "JAVA_HOME ya da JNI_INCLUDE tanimli degil")
endif()
if(ANDROID)
  set(JNI_INC "")
elseif(WIN32)
  set(JNI_INC "${JNI_BASE}" "${JNI_BASE}/win32")
elseif(APPLE AND EXISTS "${JNI_BASE}/darwin/jni_md.h")
  set(JNI_INC "${JNI_BASE}" "${JNI_BASE}/darwin")
else()
  set(JNI_INC "${JNI_BASE}" "${CMAKE_CURRENT_SOURCE_DIR}/jni_linux")
endif()

# LuaJIT statik kütüphane. Windows: tools/build_luajit.ps1; Linux: tools/build_native_linux.sh (-fPIC, -DLUAJIT_LIB).
set(LUAJIT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/LuaJIT/src")
if(NOT DEFINED LUAJIT_LIB)
  set(LUAJIT_LIB "${LUAJIT_SRC}/libluajit.a")
endif()
if(NOT EXISTS "${LUAJIT_LIB}")
  message(FATAL_ERROR "LuaJIT statik kutuphanesi yok: ${LUAJIT_LIB}")
endif()
# luajit.h derleme sırasında üretilir: kütüphanenin yanındaki (kopya/çapraz derleme) başlıklar önce aranır.
get_filename_component(LUAJIT_LIB_DIR "${LUAJIT_LIB}" DIRECTORY)
set(LUAJIT_INC "${LUAJIT_LIB_DIR}" "${LUAJIT_SRC}")

# Lua script'lerini C++ ham string literali olarak göm; script değişince yeniden yapılandır.
function(embed_lua name)
  set(src "${CMAKE_CURRENT_SOURCE_DIR}/scripts/${name}.lua")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
  file(READ "${src}" text)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gen/${name}_lua.inc" "R\"HYBRIDLUA(${text})HYBRIDLUA\"\n")
endfunction()
embed_lua(boot)
embed_lua(controller)

# Taban kod: x86-64 (SSE2) + -O3. AVX2 yalnızca cull_avx2.cpp'de; çalışma anında CPU kontrolüyle seçilir.
# v4.0 ARM64 (Android NDK arm64-v8a ya da aarch64 Linux): cull_neon.cpp, NEON ARMv8-A'da zorunlu.
set(HYBRID_OPTS -O3 -fno-exceptions -fno-rtti -Wall -Wextra)
# v7.0 macOS Universal: her dilim ayrı derlenir (tools/build_native_macos.sh, CMAKE_OSX_ARCHITECTURES tek mimari) ve
# lipo ile birleşir; LuaJIT tek derlemede iki mimariyi desteklemez.
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
  set(HYBRID_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(HYBRID_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
if(HYBRID_ARCH MATCHES "^(aarch64|arm64|ARM64)$")
  set(CULL_SRC src/cull_scalar.cpp src/cull_neon.cpp)
else()
  set(CULL_SRC src/cull_scalar.cpp src/cull_avx2.cpp)
  set_source_files_properties(src/cull_avx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()

if(WIN32)
  set(PLATFORM_SRC src/hw.cpp src/bgthrottle.cpp)
  set(EXE_STATIC -static)                                     # libc++/libunwind DLL bağımlılığı olmasın
elseif(APPLE)
  set(PLATFORM_SRC src/hw_macos.cpp src/bgthrottle_macos.cpp)
  set(EXE_STATIC "")                                          # macOS: libc++ sistemde, statik bağlama yok
  find_package(Threads REQUIRED)
else()
  set(PLATFORM_SRC src/hw_linux.cpp src/bgthrottle_linux.cpp)
  set(EXE_STATIC -static-libstdc++ -static-libgcc)            # libstdc++ sürüm bağımlılığı olmasın; glibc dinamik
  if(ANDROID)
    set(EXE_STATIC -static-libstdc++)                         # NDK: libc++_static gömülür, libc++_shared.so gerekmez
  endif()
  find_package(Threads REQUIRED)
endif()

# vault: oyun içi hesap ekranı accounts.bin'i launcher'la aynı kodla açar (Windows DPAPI / Linux ChaCha20-Poly1305).
# v5.0 çift grafik arka ucu: Vulkan loader'ı dinamik yüklenir (bağlantı zamanı Vulkan bağımlılığı yok).
set(GFX_SRC src/gfx/vk_loader.cpp src/gfx/vk_backend.cpp src/gfx/gl_backend.cpp src/gfx/backend_router.cpp)
# v7.1 hibrit Vulkan arazi hattı (src/vkt): kendi Vulkan cihazımız + GL paylaşımı. macOS'ta (Apple GL'de
# GL_EXT_memory_object yok) ve Android'de kapalı; glslangValidator yoksa da kapalı (JNI saplama derlenir).
# Shader'lar derlemede SPIR-V'ye çevrilip başlık olarak gömülür; oyunda çalışma anı derleyicisi yoktur.
set(VKT_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/Vulkan-Headers/include")
if(APPLE OR ANDROID)
  set(HYBRID_VKT_DEFAULT OFF)
else()
  set(HYBRID_VKT_DEFAULT ON)
endif()
option(HYBRID_VKT "v7.1 hibrit Vulkan arazi hatti" ${HYBRID_VKT_DEFAULT})
if(HYBRID_VKT)
  find_program(GLSLANG_VALIDATOR NAMES glslangValidator glslang
               HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/glslang/build/install/bin")
  if(NOT GLSLANG_VALIDATOR OR NOT EXISTS "${VKT_HEADERS}/vulkan/vulkan.h")
    message(WARNING "glslangValidator ya da Vulkan-Headers yok: hibrit Vulkan hatti kapali (tools/fetch_third_party.sh)")
    set(HYBRID_VKT OFF)
  endif()
endif()
set(VKT_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(VKT_GEN "${CMAKE_CURRENT_BINARY_DIR}/gen")
if(HYBRID_VKT)
  # name|dosya|ek tanımlar
  set(VKT_SHADERS "kSpvTerrainVert|terrain.vert|" "kSpvTerrainVertWide|terrain.vert|-DWIDE"
                  "kSpvTerrainFrag|terrain.frag|" "kSpvCull|cull.comp|" "kSpvHiz|hiz.comp|")
  set(VKT_SPV_INC "")
  foreach(entry ${VKT_SHADERS})
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 var)
    list(GET parts 1 file)
    list(LENGTH parts n)
    set(def "")
    if(n GREATER 2)
      list(GET parts 2 def)
    endif()
    set(out "${VKT_GEN}/spv/${var}.h")
    add_custom_command(OUTPUT "${out}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${VKT_GEN}/spv"
      COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.2 ${def} --vn ${var} -o "${out}" "${VKT_SHADER_DIR}/${file}"
      DEPENDS "${VKT_SHADER_DIR}/${file}" "${VKT_SHADER_DIR}/common.glsl"
      COMMENT "SPIR-V: ${var}" VERBATIM)
    list(APPEND VKT_SPV_INC "${out}")
  endforeach()
  set(VKT_SPV_LINES "")
  foreach(var kSpvTerrainVert kSpvTerrainVertWide kSpvTerrainFrag kSpvCull kSpvHiz)
    string(APPEND VKT_SPV_LINES "#include \"spv/${var}.h\"\n")
  endforeach()
  file(WRITE "${VKT_GEN}/shaders_spv.h.in" "#pragma once\n#include <cstdint>\n${VKT_SPV_LINES}")
  configure_file("${VKT_GEN}/shaders_spv.h.in" "${VKT_GEN}/shaders_spv.h" COPYONLY)
  add_custom_target(vkt_shaders DEPENDS ${VKT_SPV_INC})
  set(VKT_CORE_SRC src/vkt/arena.cpp src/vkt/cache.cpp src/vkt/renderer.cpp ../launcher/src/sha256.cpp)
  set(VKT_SRC ${VKT_CORE_SRC} src/vkt/gl_interop.cpp src/vkt/vkt_jni.cpp)
  # Vulkan yapıları { sType, pNext } kısmi ilk değerleriyle doldurulur (geri kalanı sıfır): uyarı gürültüsü kapalı.
  set_source_files_properties(src/vkt/renderer.cpp src/vkt/gl_interop.cpp tests/vk_terrain_test.cpp
                              PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
else()
  set(VKT_SRC src/vkt/vkt_jni_stub.cpp)
endif()

add_library(engine SHARED src/engine.cpp src/cull_mt.cpp src/lua_bridge.cpp src/controller.cpp ${CULL_SRC}
  src/vault_jni.cpp ../launcher/src/vault.cpp ${PLATFORM_SRC} ${GFX_SRC} src/gfx_jni.cpp ${VKT_SRC})
target_include_directories(engine PRIVATE ${JNI_INC} ${LUAJIT_INC} "${CMAKE_CURRENT_BINARY_DIR}/gen" src)
if(HYBRID_VKT)
  target_include_directories(engine PRIVATE "${VKT_HEADERS}")
  add_dependencies(engine vkt_shaders)
endif()
target_compile_options(engine PRIVATE ${HYBRID_OPTS})
target_link_libraries(engine PRIVATE "${LUAJIT_LIB}")
if(WIN32)
  set_target_properties(engine PROPERTIES PREFIX "" OUTPUT_NAME "engine")  # libengine.dll değil engine.dll
  target_link_options(engine PRIVATE -static -s)  # -s: sembolleri sil
  target_link_libraries(engine PRIVATE ole32 uuid shell32 winmm crypt32 bcrypt)  # createShortcut: IShellLinkW; vault: DPAPI, RNG
elseif(APPLE)
  # v7.0 macOS: libhybridengine.dylib (yalnızca JNI sembolleri dışa açık). Mod jar'ı /natives/macos/ altında taşır.
  set_target_properties(engine PROPERTIES OUTPUT_NAME "hybridengine" POSITION_INDEPENDENT_CODE ON
                        CXX_VISIBILITY_PRESET hidden C_VISIBILITY_PRESET hidden)
  target_link_libraries(engine PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
  # Statik LuaJIT sembolleri gizli kalsın: yalnızca JNI girişleri dışa açılır (Linux'taki --exclude-libs karşılığı).
  target_link_options(engine PRIVATE -Wl,-dead_strip -Wl,-undefined,error "-Wl,-exported_symbol,_Java_*")
else()
  # libengine.so: yalnızca JNI sembolleri dışa açık (LuaJIT'in lua_* sembolleri başka kütüphanelerle çakışmasın).
  set_target_properties(engine PROPERTIES OUTPUT_NAME "engine" POSITION_INDEPENDENT_CODE ON
                        CXX_VISIBILITY_PRESET hidden C_VISIBILITY_PRESET hidden)
  target_link_libraries(engine PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
  target_link_options(engine PRIVATE ${EXE_STATIC} -s -Wl,--exclude-libs,ALL -Wl,--no-undefined -Wl,-z,noexecstack)
endif()

# Doğruluk + benchmark testi (Minecraft'sız): build/native/cull_test(.exe)
add_executable(cull_test tests/cull_test.cpp src/cull_mt.cpp ${CULL_SRC})
target_compile_options(cull_test PRIVATE ${HYBRID_OPTS})
target_link_options(cull_test PRIVATE ${EXE_STATIC})
if(NOT WIN32)
  target_link_libraries(cull_test PRIVATE Threads::Threads)  # v6.3 cull_mt
endif()

# v5.0 grafik arka ucu: loader yokken, sahte Vulkan tablosuyla ve varsa gerçek sürücüyle yoklama + özellik kapıları
add_executable(gfx_test tests/gfx_test.cpp ${GFX_SRC})
target_compile_options(gfx_test PRIVATE ${HYBRID_OPTS})
target_link_options(gfx_test PRIVATE ${EXE_STATIC})
if(NOT WIN32)
  target_link_libraries(gfx_test PRIVATE ${CMAKE_DL_LIBS})
endif()

# SPSC halka: iki thread arası sıra/kayıp testi + ns/kayıt
add_executable(ring_test tests/ring_test.cpp)
target_compile_options(ring_test PRIVATE ${HYBRID_OPTS})
target_link_options(ring_test PRIVATE ${EXE_STATIC})

# LOD kontrolcüsü: histerezis senaryoları + worker thread'li uçtan uca
add_executable(controller_test tests/controller_test.cpp src/lua_bridge.cpp src/controller.cpp)
target_include_directories(controller_test PRIVATE src ${LUAJIT_INC} "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(controller_test PRIVATE ${HYBRID_OPTS})
target_link_libraries(controller_test PRIVATE "${LUAJIT_LIB}")
target_link_options(controller_test PRIVATE ${EXE_STATIC})

if(WIN32)
  # Arka plan süreç kısıcı: sahte süreçlerle EcoQoS/öncelik/askıya alma/geri alma/çökme kurtarma
  add_executable(bgthrottle_test tests/bgthrottle_test.cpp src/bgthrottle.cpp)
  target_include_directories(bgthrottle_test PRIVATE src)
  target_compile_options(bgthrottle_test PRIVATE ${HYBRID_OPTS})
  target_link_options(bgthrottle_test PRIVATE -static -municode)
  target_link_libraries(bgthrottle_test PRIVATE ole32)  # WASAPI ses oturumu taraması
elseif(APPLE)
  # v7.0 macOS: kısıcı kapalı (bgthrottle_macos.cpp), /proc tabanlı test yok. dylib yükleme testi aynı.
  target_link_libraries(ring_test PRIVATE Threads::Threads)
  target_link_libraries(controller_test PRIVATE ${CMAKE_DL_LIBS} Threads::Threads m)
  add_executable(dlopen_test tests/dlopen_test.cpp)
  target_compile_options(dlopen_test PRIVATE ${HYBRID_OPTS})
  target_link_libraries(dlopen_test PRIVATE ${CMAKE_DL_LIBS})
else()
  target_link_libraries(ring_test PRIVATE Threads::Threads)
  target_link_libraries(controller_test PRIVATE ${CMAKE_DL_LIBS} Threads::Threads m)
  # Linux kısıcı: sahte süreçlerle SIGSTOP/SIGCONT, geri alma, çökme kurtarma, PID yeniden kullanım koruması
  add_executable(bgthrottle_test tests/bgthrottle_test_linux.cpp src/bgthrottle_linux.cpp)
  target_include_directories(bgthrottle_test PRIVATE src)
  target_compile_options(bgthrottle_test PRIVATE ${HYBRID_OPTS})
  target_link_libraries(bgthrottle_test PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
  # libengine.so yükleme testi: dlopen + JNI sembolleri + JVM'siz çağrılabilen giriş noktası
  add_executable(dlopen_test tests/dlopen_test.cpp)
  target_compile_options(dlopen_test PRIVATE ${HYBRID_OPTS})
  target_link_libraries(dlopen_test PRIVATE ${CMAKE_DL_LIBS})
endif()

# v7.1 hibrit Vulkan: paket biçimi, havuz, önbellek (GPU'suz) + lavapipe/gerçek sürücüyle uçtan uca çizim testi
add_executable(pack_test tests/pack_test.cpp)
target_include_directories(pack_test PRIVATE src)
target_compile_options(pack_test PRIVATE ${HYBRID_OPTS})
target_link_options(pack_test PRIVATE ${EXE_STATIC})
if(HYBRID_VKT)
  add_executable(arena_test tests/arena_test.cpp src/vkt/arena.cpp)
  target_include_directories(arena_test PRIVATE src)
  target_compile_options(arena_test PRIVATE ${HYBRID_OPTS})
  target_link_options(arena_test PRIVATE ${EXE_STATIC})
  add_executable(vkcache_test tests/vkcache_test.cpp src/vkt/cache.cpp ../launcher/src/sha256.cpp)
  target_include_directories(vkcache_test PRIVATE src "${VKT_HEADERS}")
  target_compile_options(vkcache_test PRIVATE ${HYBRID_OPTS})
  target_link_options(vkcache_test PRIVATE ${EXE_STATIC})
  add_executable(vk_terrain_test tests/vk_terrain_test.cpp ${VKT_CORE_SRC} src/gfx/vk_loader.cpp ${CULL_SRC})
  target_include_directories(vk_terrain_test PRIVATE src "${VKT_HEADERS}" "${VKT_GEN}")
  target_compile_options(vk_terrain_test PRIVATE ${HYBRID_OPTS})
  target_link_options(vk_terrain_test PRIVATE ${EXE_STATIC})
  add_dependencies(vk_terrain_test vkt_shaders)
  if(NOT WIN32)
    target_link_libraries(vk_terrain_test PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
  endif()
  # GL <-> Vulkan paylaşımı (Linux, EGL surfaceless): yalnızca EGL başlık + kütüphanesi varsa
  find_library(EGL_LIB EGL)
  find_path(EGL_INC EGL/egl.h)
  if(NOT WIN32 AND EGL_LIB AND EGL_INC)
    add_executable(gl_interop_test tests/gl_interop_test.cpp ${VKT_CORE_SRC} src/vkt/gl_interop.cpp
      src/gfx/vk_loader.cpp ${CULL_SRC})
    target_include_directories(gl_interop_test PRIVATE src "${VKT_HEADERS}" "${VKT_GEN}" "${EGL_INC}")
    target_compile_options(gl_interop_test PRIVATE ${HYBRID_OPTS} -Wno-missing-field-initializers)
    target_link_libraries(gl_interop_test PRIVATE "${EGL_LIB}" ${CMAKE_DL_LIBS} Threads::Threads)
    add_dependencies(gl_interop_test vkt_shaders)
  endif()
endif()
