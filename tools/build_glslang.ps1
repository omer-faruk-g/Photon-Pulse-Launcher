# v7.1: glslangValidator.exe'yi third_party/glslang kaynağından llvm-mingw clang ile derler (yalnızca derleme makinesi;
# oyuna/motora girmez). PATH'te glslangValidator varsa gerek yok. Çıktı: third_party\glslang\build\install\bin
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$src  = Join-Path $root 'third_party\glslang'
if (-not (Test-Path (Join-Path $src 'CMakeLists.txt'))) { throw "glslang kaynagi yok: bash tools/fetch_third_party.sh" }
$bin  = Join-Path $src 'build\install\bin\glslangValidator.exe'
if (Test-Path $bin) { "glslangValidator hazir: $bin"; return }
& cmake -S $src -B (Join-Path $src 'build') -G 'MinGW Makefiles' -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ `
    -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=$(Join-Path $src 'build\install')" -DENABLE_OPT=OFF `
    -DGLSLANG_TESTS=OFF -DENABLE_HLSL=OFF -DENABLE_SPVREMAPPER=OFF -DBUILD_SHARED_LIBS=OFF -DGLSLANG_ENABLE_INSTALL=ON `
    -DENABLE_GLSLANG_BINARIES=ON -DCMAKE_EXE_LINKER_FLAGS=-static | Out-Null
if ($LASTEXITCODE -ne 0) { throw "glslang yapilandirma basarisiz" }
& cmake --build (Join-Path $src 'build') --target install -j 8
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $bin)) { throw "glslangValidator derlenemedi" }
& $bin --version | Select-Object -First 1
