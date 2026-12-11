# HybridLauncher.exe'yi llvm-mingw clang + CMake ile derler. Cikti: build/launcher/HybridLauncher.exe
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$build = if ($env:HYBRID_LAUNCHER_BUILD) { $env:HYBRID_LAUNCHER_BUILD } else { Join-Path $root 'build\launcher' }  # ayri klasor (ornegin AV kilidi)

& cmake -S (Join-Path $root 'launcher') -B $build -G 'MinGW Makefiles' `
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=llvm-windres -DCMAKE_BUILD_TYPE=Release | Out-Null
if ($LASTEXITCODE -ne 0) { throw "cmake yapilandirma basarisiz" }
& cmake --build $build -j 8 2>&1 | Where-Object { $_ -notmatch '^\[ *\d+%\] (Building|Linking|Built)' }
if ($LASTEXITCODE -ne 0) { throw "HybridLauncher derlemesi basarisiz" }

$test = Join-Path $build 'viaproto_test.exe'
if (Test-Path $test) { & $test | Select-Object -Last 1; if ($LASTEXITCODE -ne 0) { throw "viaproto_test basarisiz" } }
$test = Join-Path $build 'modscan_test.exe'
if (Test-Path $test) { & $test | Select-Object -Last 1; if ($LASTEXITCODE -ne 0) { throw "modscan_test basarisiz" } }

$exe  = Join-Path $build 'HybridLauncher.exe'
$deps = & llvm-objdump.exe -p $exe | Select-String -CaseSensitive 'DLL Name:' | ForEach-Object { ($_ -split ':')[1].Trim() }
$bad  = $deps | Where-Object { $_ -match 'libc\+\+|libunwind|libgcc|libstdc|libwinpthread|glfw' }
if ($bad) { throw "Istenmeyen DLL bagimliligi: $($bad -join ', ')" }
"HybridLauncher hazir: $exe ($([math]::Round((Get-Item $exe).Length/1KB)) KB) | bagimliliklar: $($deps -join ', ')"
