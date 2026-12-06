# Modpack'i projeye (bundled_modpack/) alir, ModOrchestrator kurallarini uygular, manifest yazar.
#   tools\import_modpack.ps1 -Source <...\game\mods>       ilk ice aktarma (config: Source'un yanindaki config\)
#   tools\import_modpack.ps1 -Rebaseline                    ilk acilistan sonra: modlarin normalize ettigi config'leri
#                                                           sj'den geri al (yoksa kilit her acilista "onarim" yapar)
#   -EntityHiZ                                              entity Hi-Z gelince EntityCulling occlusion'i kapatir
# Sonra tools\install.ps1 paketi versions\sj\hybridengine\modpack altina kurar ve eslitler.
param(
    [string]$Source,
    [switch]$Rebaseline,
    [switch]$EntityHiZ,
    [string]$GameDir = "$env:APPDATA\.minecraft\versions\sj"
)
$ErrorActionPreference = 'Stop'
$root   = Split-Path -Parent $PSScriptRoot
$bundle = Join-Path $root 'bundled_modpack'
. (Join-Path $PSScriptRoot 'modpack_manifest.ps1')

# Paketten alinmayanlar: sj'deki daha yeni surumleri kalir (Sodium 0.7.3 mixin'lerimiz icin sart).
$skipJars = @('sodium-fabric-0.6.*', 'fabric-api-0.128.*')
# sj'den alinan jar'lar (hybridengine jar'ini install.ps1 ekler).
$sjJars = @('sodium-fabric-0.7.*', 'fabric-api-0.129.*')
# Yalnizca paketteki modlarin config'leri; diger paketlerden kalan Forge config'leri alinmaz.
$packCfg = @(
    'appleskin.json5', 'badoptimizations.txt', 'chunky/config.json', 'clean-debug.json', 'cullleaves.json',
    'dynamic_fps.json', 'entity-view-distance.json', 'entityculling.json', 'exordium.json',
    'ferritecore.mixin.properties', 'fzzy_config/keybinds.toml', 'gammautils.json', 'immediatelyfast.json',
    'justzoom/config.txt', 'lithium.properties', 'midnightlib.json', 'modernfix-mixins.properties', 'modmenu.json',
    'moreculling.toml', 'packetfixer.properties', 'particle_core_config.toml',
    'particle_core_disabled_optimizations.json', 'sodium-extra-options.json', 'sodium-extra.properties')
# Sodium 0.7 bicimli dosyalar sj'den (paketteki 0.6 bicimli olanlar alinmaz).
$sjCfg = @('sodium-options.json', 'sodium-mixins.properties')

function Copy-Rel([string]$From, [string]$To, [string]$Rel) {
    $src = Join-Path $From $Rel
    if (-not (Test-Path $src)) { "  yok, atlandi: $Rel"; return }
    $dst = Join-Path $To $Rel
    New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
    Copy-Item $src $dst -Force
}

if ($Rebaseline) {
    if (-not (Test-Path "$bundle\config")) { throw "Once -Source ile ice aktar" }
    $n = 0
    foreach ($f in Get-ChildItem "$bundle\config" -File -Recurse) {
        $rel = $f.FullName.Substring("$bundle\config".Length + 1)
        $live = Join-Path "$GameDir\config" $rel
        if ((Test-Path $live) -and (Get-FileHash $live).Hash -ne (Get-FileHash $f.FullName).Hash) {
            Copy-Item $live $f.FullName -Force; "  tazelendi: $rel"; $n++
        }
    }
    "Rebaseline: $n config sj'den alindi"
} else {
    if (-not $Source -or -not (Test-Path $Source)) { throw "-Source <modpack mods klasoru> gerekli" }
    $srcCfg = Join-Path (Split-Path $Source) 'config'
    if (Test-Path $bundle) { Remove-Item "$bundle\mods", "$bundle\config" -Recurse -Force -ErrorAction SilentlyContinue }
    New-Item -ItemType Directory -Force "$bundle\mods", "$bundle\config" | Out-Null

    foreach ($j in Get-ChildItem $Source -File -Filter '*.jar') {
        if ($skipJars | Where-Object { $j.Name -like $_ }) { "  alinmadi (sj surumu kalir): $($j.Name)"; continue }
        Copy-Item $j.FullName "$bundle\mods" -Force
    }
    foreach ($p in $sjJars) {
        $j = Get-ChildItem "$GameDir\mods" -File -Filter $p | Select-Object -First 1
        if (-not $j) { throw "sj'de bulunamadi: $p" }
        Copy-Item $j.FullName "$bundle\mods" -Force
    }
    foreach ($c in $packCfg) { Copy-Rel $srcCfg "$bundle\config" $c }
    foreach ($c in $sjCfg)   { Copy-Rel "$GameDir\config" "$bundle\config" $c }
}

# ModOrchestrator: kurallar tek yerde (Java). Siniflar tools\build_mod.ps1 / gradlew build ile derlenmis olmali.
$classes = Join-Path $root 'mod\build\classes\java\main'
if (-not (Test-Path "$classes\com\hybridengine\pack\ModOrchestrator.class")) { throw "Once modu derle (ModOrchestrator.class yok)" }
$java = if ($env:JAVA_HOME) { Join-Path $env:JAVA_HOME 'bin\java.exe' } else { 'java' }
$orchArgs = @('-cp', $classes, 'com.hybridengine.pack.ModOrchestrator', $bundle)
if ($EntityHiZ) { $orchArgs += '--entity-hiz' }
& $java @orchArgs
if ($LASTEXITCODE -ne 0) { throw "ModOrchestrator basarisiz" }

$count = Write-ModpackManifest $bundle
"Paket: $((Get-ChildItem "$bundle\mods" -Filter *.jar).Count) jar + $((Get-ChildItem "$bundle\config" -File -Recurse).Count) config | manifest $count dosya"
Get-ChildItem "$bundle\mods" -Filter *.jar | Sort-Object Name | ForEach-Object { "  {0,-52} {1,8:N0} KB" -f $_.Name, ($_.Length / 1KB) }
"Sonraki adim: tools\install.ps1"
