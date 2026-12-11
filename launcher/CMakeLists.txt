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

set(SRC src/main.cpp src/json.cpp src/launch.cpp src/modpack.cpp src/modscan.cpp src/net.cpp src/platform.cpp src/props.cpp src/sha256.cpp src/sha512.cpp src/skin.cpp src/bgwatch.cpp src/viaproto.cpp src/ui.cpp)
if(WIN32)
  list(APPEND SRC src/launcher.rc)
endif()
add_executable(HybridLauncher WIN32 ${SRC})
target_include_directories(HybridLauncher PRIVATE src "${TP}/stb")
target_compile_options(HybridLauncher PRIVATE -O2 -Wall -Wextra)
find_package(Threads REQUIRED)
target_link_libraries(HybridLauncher PRIVATE imgui Threads::Threads)  # mod tarayıcısı arka plan iş parçacığı
if(WIN32)
  target_link_options(HybridLauncher PRIVATE -static -s)
  target_link_libraries(HybridLauncher PRIVATE shell32 winhttp)  # bekçi: CommandLineToArgvW; Modrinth: WinHTTP, VirusTotal: ShellExecute
else()
  target_link_options(HybridLauncher PRIVATE -static-libstdc++ -static-libgcc -s)
endif()

# Birim testi (pencere/GL yok): ViaFabricPlus settings.json düzenlemesi.
add_executable(viaproto_test tests/viaproto_test.cpp src/viaproto.cpp src/platform.cpp)
target_include_directories(viaproto_test PRIVATE src)
target_compile_options(viaproto_test PRIVATE -O2 -Wall -Wextra)

# Birim testi (ağ yok): SHA-512, Modrinth istek/yanıtı, tarama ve bekletme/onay/devre dışı taşımaları.
add_executable(modscan_test tests/modscan_test.cpp src/modscan.cpp src/modpack.cpp src/net.cpp src/json.cpp
  src/sha256.cpp src/sha512.cpp src/platform.cpp)
target_include_directories(modscan_test PRIVATE src)
target_compile_options(modscan_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_libraries(modscan_test PRIVATE shell32 winhttp)
endif()
