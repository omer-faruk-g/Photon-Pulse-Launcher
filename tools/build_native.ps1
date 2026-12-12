# engine.dll'i llvm-mingw clang + CMake (MinGW Makefiles) ile derler.
# Cikti: build/native/engine.dll
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build\native'

if (-not (Test-Path (Join-Path $root 'third_party\LuaJIT\src\libluajit.a'))) {
    & (Join-Path $PSScriptRoot 'build_luajit.ps1')
}

& cmake -S (Join-Path $root 'native') -B $build -G 'MinGW Makefiles' `
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw "cmake yapilandirma basarisiz" }

& cmake --build $build -j 8
if ($LASTEXITCODE -ne 0) { throw "engine.dll derlemesi basarisiz" }

# v5.0 grafik arka ucu testi: sahte Vulkan tablosu + bu bilgisayarin gercek Vulkan surucusu (yoksa "loader yok" yolu)
& (Join-Path $build 'gfx_test.exe') | Select-Object -Last 2
if ($LASTEXITCODE -ne 0) { throw "gfx_test basarisiz" }

$dll = Join-Path $build 'engine.dll'
# Bagimlilik kontrolu: sadece Windows sistem DLL'leri olmali.
$deps = & llvm-objdump.exe -p $dll | Select-String -CaseSensitive 'DLL Name:' | ForEach-Object { ($_ -split ':')[1].Trim() }
$bad  = $deps | Where-Object { $_ -match 'libc\+\+|libunwind|libgcc|libstdc|libwinpthread|lua' }
if ($bad) { throw "Istenmeyen DLL bagimliligi: $($bad -join ', ')" }
"engine.dll hazir: $dll ($([math]::Round((Get-Item $dll).Length/1KB)) KB) | bagimliliklar: $($deps -join ', ')"
