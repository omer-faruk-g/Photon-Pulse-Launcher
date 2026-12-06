# LuaJIT'i llvm-mingw ile statik kütüphane (libluajit.a) olarak derler.
# Çıktı: third_party/LuaJIT/src/libluajit.a
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$src  = Join-Path $root 'third_party\LuaJIT\src'

if (-not (Test-Path $src)) {
    # Kaynak yoksa resmi depodan v2.1 dalini indir (third_party git'e eklenmez).
    & git clone --depth 1 --branch v2.1 https://github.com/LuaJIT/LuaJIT (Join-Path $root 'third_party\LuaJIT')
    if ($LASTEXITCODE -ne 0) { throw "LuaJIT indirilemedi" }
}

# BUILDMODE=static: DLL yerine .a üret, engine.dll içine gömülecek.
& mingw32-make -C $src BUILDMODE=static -j8 libluajit.a
if ($LASTEXITCODE -ne 0) { throw "LuaJIT derlemesi basarisiz (exit $LASTEXITCODE)" }

$lib = Join-Path $src 'libluajit.a'
if (-not (Test-Path $lib)) { throw "libluajit.a uretilmedi" }
"LuaJIT hazir: $lib ($([math]::Round((Get-Item $lib).Length/1KB)) KB)"
