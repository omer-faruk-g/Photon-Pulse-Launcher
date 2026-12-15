# engine.dll'i llvm-mingw clang + CMake (MinGW Makefiles) ile derler.
# Cikti: build/native/engine.dll
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build\native'

if (-not (Test-Path (Join-Path $root 'third_party\LuaJIT\src\libluajit.a'))) {
    & (Join-Path $PSScriptRoot 'build_luajit.ps1')
}

# v7.1: shader'lar SPIR-V'ye derlemede cevrilir; PATH'te glslangValidator yoksa kaynaktan derlenir.
if (-not (Get-Command glslangValidator -ErrorAction SilentlyContinue)) { & (Join-Path $PSScriptRoot 'build_glslang.ps1') }

& cmake -S (Join-Path $root 'native') -B $build -G 'MinGW Makefiles' `
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw "cmake yapilandirma basarisiz" }
if (-not (Select-String -Path (Join-Path $build 'CMakeCache.txt') -Pattern '^HYBRID_VKT:BOOL=ON' -Quiet)) {
    throw "hibrit Vulkan hatti kapali kaldi (glslang/Vulkan-Headers: bash tools/fetch_third_party.sh)"
}

& cmake --build $build -j 8
if ($LASTEXITCODE -ne 0) { throw "engine.dll derlemesi basarisiz" }

# v5.0 grafik arka ucu testi: sahte Vulkan tablosu + bu bilgisayarin gercek Vulkan surucusu (yoksa "loader yok" yolu)
& (Join-Path $build 'gfx_test.exe') | Select-Object -Last 2
if ($LASTEXITCODE -ne 0) { throw "gfx_test basarisiz" }

# v7.1 hibrit Vulkan arazi testleri (vk_terrain_test Vulkan 1.2 cihazi yoksa ATLANDI yazar)
foreach ($t in 'pack_test', 'arena_test', 'vkcache_test', 'vk_terrain_test') {
    & (Join-Path $build "$t.exe") | Select-Object -Last 1
    if ($LASTEXITCODE -ne 0) { throw "$t basarisiz" }
}

$dll = Join-Path $build 'engine.dll'
# Bagimlilik kontrolu: sadece Windows sistem DLL'leri olmali.
$deps = & llvm-objdump.exe -p $dll | Select-String -CaseSensitive 'DLL Name:' | ForEach-Object { ($_ -split ':')[1].Trim() }
$bad  = $deps | Where-Object { $_ -match 'libc\+\+|libunwind|libgcc|libstdc|libwinpthread|lua' }
if ($bad) { throw "Istenmeyen DLL bagimliligi: $($bad -join ', ')" }
"engine.dll hazir: $dll ($([math]::Round((Get-Item $dll).Length/1KB)) KB) | bagimliliklar: $($deps -join ', ')"
