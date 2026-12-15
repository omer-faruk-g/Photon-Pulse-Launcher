cmake_minimum_required(VERSION 3.20)
project(pplg LANGUAGES C CXX)

# PPL Guard (pplg): launcher'dan ayrı, isteğe bağlı çalışan güvenlik tarayıcısı.
# KURAL: native/ (engine.dll / libengine.so) ve mod/ ile hiçbir kaynak dosya paylaşılmaz. Oyun motoruna bağlanmaz.
# Windows: tools/build_pplg.ps1 (llvm-mingw) -> pplg.exe (statik)   Linux: tools/build_pplg.sh -> pplg
# macOS: tools/build_pplg_macos.sh -> Universal pplg (arm64 + x86_64)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(TP "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")

# ---- libyara 4.5.5 (BSD-3-Clause, VirusTotal), tools/fetch_third_party.sh ile sabit sürüm ----
# OpenSSL yok: hash ve authenticode modülleri kapalı. Süreç belleği taranmaz (proc/none.c).
set(Y "${TP}/yara/libyara")
set(YARA_SRC
  ${Y}/modules/tests/tests.c ${Y}/modules/elf/elf.c ${Y}/modules/math/math.c ${Y}/modules/time/time.c
  ${Y}/modules/pe/pe.c ${Y}/modules/pe/pe_utils.c ${Y}/modules/console/console.c ${Y}/modules/string/string.c
  ${Y}/grammar.c ${Y}/ahocorasick.c ${Y}/arena.c ${Y}/atoms.c ${Y}/base64.c ${Y}/bitmask.c ${Y}/compiler.c ${Y}/endian.c
  ${Y}/exec.c ${Y}/exefiles.c ${Y}/filemap.c ${Y}/hash.c ${Y}/hex_grammar.c ${Y}/hex_lexer.c ${Y}/lexer.c ${Y}/libyara.c
  ${Y}/mem.c ${Y}/modules.c ${Y}/notebook.c ${Y}/object.c ${Y}/parser.c ${Y}/proc.c ${Y}/re.c ${Y}/re_grammar.c
  ${Y}/re_lexer.c ${Y}/rules.c ${Y}/scan.c ${Y}/scanner.c ${Y}/simple_str.c ${Y}/sizedstr.c ${Y}/stack.c ${Y}/stopwatch.c
  ${Y}/strutils.c ${Y}/stream.c ${Y}/tlshc/tlsh.c ${Y}/tlshc/tlsh_impl.c ${Y}/tlshc/tlsh_util.c ${Y}/threading.c
  ${Y}/proc/none.c)
add_library(yara STATIC ${YARA_SRC})
target_include_directories(yara PUBLIC ${Y}/include PRIVATE ${Y})
target_compile_definitions(yara PRIVATE USE_NO_PROC NDEBUG BUCKETS_128=1 CHECKSUM_1B=1)
if(WIN32)
  target_compile_definitions(yara PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_compile_options(yara PRIVATE -O2 -w)
if(NOT WIN32)
  target_link_libraries(yara PUBLIC m pthread)
endif()

# ---- Kural seti: pplg_rules.yar derleme sırasında ikiliye gömülür (dışarıdan değiştirilemez) ----
set(RULES_INC "${CMAKE_CURRENT_BINARY_DIR}/gen/pplg_rules.inc")
add_custom_command(OUTPUT ${RULES_INC}
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/rules/pplg_rules.yar -DOUT=${RULES_INC}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_rules.cmake
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/rules/pplg_rules.yar ${CMAKE_CURRENT_SOURCE_DIR}/embed_rules.cmake VERBATIM)
add_custom_target(pplg_rules DEPENDS ${RULES_INC})

set(CORE src/scan.cpp src/zipwalk.cpp src/yara_engine.cpp src/os_engine.cpp src/report.cpp src/sha256.cpp src/fsutil.cpp)
add_library(pplg_core STATIC ${CORE})
add_dependencies(pplg_core pplg_rules)
target_include_directories(pplg_core PUBLIC src "${TP}/stb" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")
target_compile_options(pplg_core PRIVATE -O2 -Wall -Wextra)
target_link_libraries(pplg_core PUBLIC yara)

add_executable(pplg src/main.cpp)
target_link_libraries(pplg PRIVATE pplg_core)
target_compile_options(pplg PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_options(pplg PRIVATE -static -s -municode)
elseif(APPLE)
  target_link_options(pplg PRIVATE -Wl,-dead_strip)  # v7.0 macOS: libc++ sistemde; Universal ikili lipo ile (tools/build_pplg_macos.sh)
else()
  target_link_options(pplg PRIVATE -static-libstdc++ -static-libgcc -s)
endif()

# Birim testi: sahte zararlı örnekler test sırasında üretilir (depoda gerçek zararlı yok).
add_executable(pplg_test tests/pplg_test.cpp)
target_link_libraries(pplg_test PRIVATE pplg_core)
target_compile_options(pplg_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_options(pplg_test PRIVATE -static)
endif()
