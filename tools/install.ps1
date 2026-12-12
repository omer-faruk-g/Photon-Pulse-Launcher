# Derlenen modu TLauncher mods klasorlerine kopyalar.
# TLauncher modpack'leri (sj gibi) kendi oyun klasorunu kullanir: versions\<ad>\mods. Genel .minecraft\mods'u okumazlar.
# Sadece kendi eski hybridengine-*.jar dosyalarimizi degistirir; diger modlara dokunmaz.
# bundled_modpack\ varsa (tools\import_modpack.ps1): paket <GameDir>\hybridengine\modpack altina kurulur, manifest
# yazilir ve GameDir eslitlenir (manifest disi jar'lar silinmez, mods\.hybrid_disabled\ altina tasinir).
param(
    [string[]]$Mods = @("$env:APPDATA\.minecraft\mods", "$env:APPDATA\.minecraft\versions\sj\mods"),
    [string]$GameDir = "$env:APPDATA\.minecraft\versions\sj"
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# v4.0: yalnizca evrensel jar (hybridengine-<surum>.jar); -mc1.21.8 / -sources ara ciktilari atlanir.
$jar = Get-ChildItem (Join-Path $root 'mod\build\libs') -Filter 'hybridengine-*.jar' -ErrorAction SilentlyContinue |
       Where-Object { $_.Name -match '^hybridengine-[\d.]+\.jar$' } | Select-Object -First 1
if (-not $jar) { throw "Once tools\build_mod.ps1 calistir" }

foreach ($dir in $Mods) {
    if (-not (Test-Path $dir)) { "Atlandi (klasor yok): $dir"; continue }
    Get-ChildItem $dir -Filter 'hybridengine-*.jar' | Where-Object { $_.Name -ne $jar.Name } | Remove-Item
    Copy-Item $jar.FullName (Join-Path $dir $jar.Name) -Force
    "Kuruldu: $(Join-Path $dir $jar.Name)"
}

$bundle = Join-Path $root 'bundled_modpack'
if (Test-Path "$bundle\mods") {
    . (Join-Path $PSScriptRoot 'modpack_manifest.ps1')
    $pack  = Join-Path $GameDir 'hybridengine\modpack'
    $files = Join-Path $pack 'files'
    if (Test-Path $files) { Remove-Item $files -Recurse -Force }
    New-Item -ItemType Directory -Force "$files\mods" | Out-Null
    Copy-Item "$bundle\mods\*.jar" "$files\mods" -Force
    Copy-Item "$bundle\config" $files -Recurse -Force
    Copy-Item $jar.FullName "$files\mods" -Force
    $count = Write-ModpackManifest $files
    Move-Item (Join-Path $files 'manifest.json') (Join-Path $pack 'manifest.json') -Force

    # Eslitleme: paketteki her dosya oyun klasorune; manifest disi jar'lar kapatilir.
    Copy-Item "$files\mods\*.jar" "$GameDir\mods" -Force
    Copy-Item "$files\config\*" "$GameDir\config" -Recurse -Force
    $allowed = (Get-ChildItem "$files\mods" -Filter *.jar).Name
    $off = Join-Path $GameDir 'mods\.hybrid_disabled'
    foreach ($j in Get-ChildItem "$GameDir\mods" -File -Filter *.jar) {
        if ($allowed -notcontains $j.Name) {
            New-Item -ItemType Directory -Force $off | Out-Null
            Move-Item $j.FullName (Join-Path $off $j.Name) -Force
            "  manifest disi jar kapatildi: $($j.Name)"
        }
    }
    "Modpack kuruldu: $pack ($count dosya, kilitli)"
}
# Kurulu HybridLauncher varsa yeni derlemeyle guncellenir (launcher aciksa atlanir).
$ldst = Join-Path $GameDir 'hybridengine\launcher\HybridLauncher.exe'
$lsrc = Join-Path $(if ($env:HYBRID_LAUNCHER_BUILD) { $env:HYBRID_LAUNCHER_BUILD } else { Join-Path $root 'build\launcher' }) 'HybridLauncher.exe'
if ((Test-Path $ldst) -and (Test-Path $lsrc)) {
    if (Get-Process HybridLauncher -ErrorAction SilentlyContinue) { "HybridLauncher acik: guncellenmedi" }
    else { Copy-Item $lsrc $ldst -Force; "HybridLauncher guncellendi: $ldst" }
}
"TLauncher'dan sj profilini baslat; log: versions\sj\logs\latest.log"
