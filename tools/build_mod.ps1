# engine.dll + Fabric modunu derler. Cikti: mod/build/libs/hybridengine-<surum>.jar
# Not: Loom 1.19 Gradle'in Java 25+ ile calismasini ister; mod yine Java 21 bytecode uretir (release=21).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

& (Join-Path $PSScriptRoot 'build_native.ps1')

# Gradle icin JDK 25+ bul (once HYBRID_GRADLE_JDK, sonra ~/.jdks).
$jdk = $env:HYBRID_GRADLE_JDK
if (-not $jdk) {
    $jdk = Get-ChildItem "$env:USERPROFILE\.jdks" -Directory -ErrorAction SilentlyContinue |
           Where-Object { $_.Name -match '^(jdk-)?(2[5-9]|[3-9]\d)' -and (Test-Path "$($_.FullName)\bin\java.exe") } |
           Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $jdk) { throw "Gradle icin JDK 25+ bulunamadi; HYBRID_GRADLE_JDK ayarla" }

$modDir = Join-Path $root 'mod'
$out = Join-Path $root 'build\gradle-out.txt'
# Masaustundeki klasorler ReadOnly isaretli olusabiliyor; Gradle eski ciktilari silemeyip "Failed to clean up stale outputs" der.
foreach ($b in 'build', 'core\build') { if (Test-Path (Join-Path $modDir $b)) { & attrib.exe -R (Join-Path $modDir "$b\*") /S /D } }
$oldJavaHome = $env:JAVA_HOME
try {
    $env:JAVA_HOME = $jdk
    # Start-Process -Wait yeni baslayan Gradle daemon'unu da bekliyordu (asili kaliyordu): cagri operatoru yalnizca
    # gradlew istemcisini bekler.
    Push-Location $modDir
    # PS 5.1'de yerel komutun stderr'i ErrorActionPreference=Stop ile istisnaya donusur: bu cagri icin Continue.
    $eap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { & (Join-Path $modDir 'gradlew.bat') build --console=plain > $out 2> "$out.err"; $code = $LASTEXITCODE }
    finally { $ErrorActionPreference = $eap; Pop-Location }
} finally { $env:JAVA_HOME = $oldJavaHome }
if ($code -ne 0) { Get-Content "$out.err" -Tail 40; throw "gradle build basarisiz (log: $out)" }

$jar = Get-ChildItem (Join-Path $modDir 'build\libs') -Filter 'hybridengine-*.jar' |
       Where-Object { $_.Name -match '^hybridengine-[\d.]+\.jar$' } | Select-Object -First 1
if (-not $jar) { throw "evrensel mod jar bulunamadi" }
"Mod hazir (evrensel): $($jar.FullName)"

# v4.0: launcher evrensel jar'i buradan alir ve 1.21.7-1.21.8 disindaki kategorilerin mods klasorune esitler.
$engine = Join-Path $env:APPDATA '.minecraft\photonpulse\engine'
New-Item -ItemType Directory -Force $engine | Out-Null
Get-ChildItem $engine -Filter 'hybridengine-*.jar' | Where-Object { $_.Name -ne $jar.Name } | Remove-Item
Copy-Item $jar.FullName (Join-Path $engine $jar.Name) -Force
"Motor klasorune kopyalandi: $engine"
