# FPS kapısı, bu bilgisayarın GERÇEK ekran kartıyla: main'deki (önceki) ve bu klasördeki (yeni) HybridEngine'i aynı
# sahnede (bench/ ölçer modu) ABBA sırasıyla ölçer, karşılaştırır. Ortalama FPS %0,1'den fazla düşerse çıkış kodu 1.
#
# Kullanım (depo kökünde):  powershell -ExecutionPolicy Bypass -File tools\fpsgate\run_local.ps1
#   -Base origin/main   önceki sürüm (dal, etiket, commit)
#   -Rounds 3           her sürüm için tur
#   -Resolution 1280x720
#   -Tolerance 0.1
# Gerekenler: git, Python 3.9+ (py ya da python), build_mod.ps1'in istediği araçlar (llvm-mingw, cmake, JDK 25+).
# Oyunun kendisini ve Java'sını portablemc indirir. Tüm dosyalar %LOCALAPPDATA%\PPL\fpsgate altına yazılır
# (Masaüstüne ve depoya hiçbir şey yazılmaz). Ölçüm sırasında bilgisayarı kullanmayın: pencere odağı ve arka plan
# işleri FPS'i değiştirir.
param(
    [string]$Base = 'origin/main',
    [int]$Rounds = 3,
    [string]$Resolution = '1280x720',
    [double]$Tolerance = 0.1
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$work = Join-Path $env:LOCALAPPDATA 'PPL\fpsgate'
New-Item -ItemType Directory -Force $work | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$results = Join-Path $work "results-$stamp"

function Find-Python {
    foreach ($c in @(@('py', '-3'), @('python'), @('python3'))) {
        $exe = Get-Command $c[0] -ErrorAction SilentlyContinue
        if ($exe) {
            $args0 = @($c | Select-Object -Skip 1)
            & $exe.Source @args0 -c "import sys; sys.exit(0 if sys.version_info >= (3, 9) else 1)" 2>$null
            if ($LASTEXITCODE -eq 0) { $r = @($exe.Source) + $args0; return , $r }
        }
    }
    throw "Python 3.9+ bulunamadi (https://www.python.org/downloads/ ya da: winget install Python.Python.3.12)"
}

function Find-GradleJdk {
    $jdk = $env:HYBRID_GRADLE_JDK
    if (-not $jdk) {
        $jdk = Get-ChildItem "$env:USERPROFILE\.jdks" -Directory -ErrorAction SilentlyContinue |
               Where-Object { $_.Name -match '^(jdk-)?(2[5-9]|[3-9]\d)' -and (Test-Path "$($_.FullName)\bin\java.exe") } |
               Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $jdk) { throw "Gradle icin JDK 25+ bulunamadi; HYBRID_GRADLE_JDK ayarla" }
    return $jdk
}

function Invoke-Gradle([string]$projectDir, [string[]]$tasks, [string]$wrapperDir) {
    $old = $env:JAVA_HOME
    $eap = $ErrorActionPreference
    try {
        $env:JAVA_HOME = $script:gradleJdk
        $ErrorActionPreference = 'Continue'
        $log = Join-Path $work "gradle-$(Split-Path -Leaf $projectDir)-$stamp.txt"
        & (Join-Path $wrapperDir 'gradlew.bat') -p $projectDir @tasks --console=plain > $log 2>&1
        if ($LASTEXITCODE -ne 0) { Get-Content $log -Tail 40; throw "gradle $tasks basarisiz ($projectDir, log: $log)" }
    } finally { $env:JAVA_HOME = $old; $ErrorActionPreference = $eap }
}

# HybridEngine evrensel jar'ını verilen kaynak klasöründen derler (engine.dll dahil). build_mod.ps1'den farkı:
# jar'ı oyuncunun motor klasörüne KOPYALAMAZ (ölçüm, kullanılan kurulumu değiştirmemeli).
function Build-Engine([string]$src) {
    Write-Host "== HybridEngine derleniyor: $src"
    & (Join-Path $src 'tools\build_native.ps1') | Out-Host
    $modDir = Join-Path $src 'mod'
    foreach ($b in 'build', 'core\build') { if (Test-Path (Join-Path $modDir $b)) { & attrib.exe -R (Join-Path $modDir "$b\*") /S /D } }
    Invoke-Gradle $modDir @('universalJar') $modDir
    # build\libs eski sürümlerin jar'larını da tutabilir (ör. hybridengine-3.0.0.jar): yalnızca bu kaynağın sürümü alınır.
    $ver = ((Get-Content (Join-Path $modDir 'gradle.properties')) -match '^version=' | Select-Object -First 1) -replace '^version=', ''
    $jar = Get-Item (Join-Path $modDir "build\libs\hybridengine-$($ver.Trim()).jar") -ErrorAction SilentlyContinue
    if (-not $jar) { throw "evrensel jar yok: $modDir\build\libs\hybridengine-$ver.jar" }
    return $jar.FullName
}

$py = Find-Python
$pyExe = $py[0]; $pyArgs = @($py | Select-Object -Skip 1)
$script:gradleJdk = Find-GradleJdk
$gate = Join-Path $root 'tools\fpsgate\fpsgate.py'

# 1) Fabric API + Sodium (Modrinth SHA-512); Sodium aynı zamanda HybridEngine derlemesinin compileOnly bağımlılığı.
$mods = Join-Path $work 'mods'
& $pyExe @pyArgs $gate fetch-mods $mods
if ($LASTEXITCODE -ne 0) { throw "mod indirme basarisiz" }
$sodium = Get-ChildItem $mods -Filter 'sodium-fabric-*.jar' | Select-Object -First 1

# 2) Önceki sürüm: ayrı git worktree (bu klasördeki değişikliklere dokunmaz).
# PS 5.1: git'in stderr'i (ör. eski worktree silme uyarıları) 'Stop' altında betiği durdurmasın; çıkış kodu yine kontrol edilir.
$ErrorActionPreference = 'Continue'
& git -C $root fetch -q origin
$baseSha = (& git -C $root rev-parse $Base).Trim()
$baseSrc = Join-Path $work 'src-base'
# Gradle/glslang çıktısı 260 karakter sınırını aşar: git ve Remove-Item silemez, \\?\ önekiyle rd siler.
function Remove-BaseSrc { if (Test-Path $baseSrc) { & git -C $root worktree remove --force $baseSrc 2>$null; & cmd.exe /c "rd /s /q `"\\?\$baseSrc`"" 2>$null } }
Remove-BaseSrc
& git -C $root worktree prune
& git -C $root worktree add --detach $baseSrc $baseSha | Out-Host
if ($LASTEXITCODE -ne 0) { throw "worktree olusturulamadi: $Base" }
$ErrorActionPreference = 'Stop'
# git'te olmayan ama derlemenin istediği dosyalar: Gradle wrapper jar'ı, üçüncü taraf kaynaklar (bağlantı), Sodium.
Copy-Item (Join-Path $root 'mod\gradle\wrapper\gradle-wrapper.jar') (Join-Path $baseSrc 'mod\gradle\wrapper\') -Force
if (-not (Test-Path (Join-Path $baseSrc 'third_party'))) {
    New-Item -ItemType Junction -Path (Join-Path $baseSrc 'third_party') -Target (Join-Path $root 'third_party') | Out-Null
}
foreach ($s in $root, $baseSrc) {
    New-Item -ItemType Directory -Force (Join-Path $s 'mod\libs') | Out-Null
    Copy-Item $sodium.FullName (Join-Path $s 'mod\libs\') -Force
}

$baseJar = Build-Engine $baseSrc
$headJar = Build-Engine $root
# İki jar aynı adı taşıyabilir (sürüm numarası değişmediyse): ayrı klasörlere kopyalanır.
$jars = Join-Path $work 'jars'
foreach ($d in 'base', 'head') { New-Item -ItemType Directory -Force (Join-Path $jars $d) | Out-Null; Get-ChildItem (Join-Path $jars $d) | Remove-Item -Force }
Copy-Item $baseJar (Join-Path $jars 'base\') ; Copy-Item $headJar (Join-Path $jars 'head\')
$baseJar = (Get-ChildItem (Join-Path $jars 'base') -Filter *.jar | Select-Object -First 1).FullName
$headJar = (Get-ChildItem (Join-Path $jars 'head') -Filter *.jar | Select-Object -First 1).FullName

# 3) Ölçer modu (bench/) bu klasörden.
Write-Host "== PPL Bench derleniyor"
Invoke-Gradle (Join-Path $root 'bench') @('build') (Join-Path $root 'mod')
$benchJar = Get-ChildItem (Join-Path $root 'bench\build\libs') -Filter 'pplbench-*.jar' |
            Where-Object { $_.Name -match '^pplbench-[\d.]+\.jar$' } | Select-Object -First 1

# 4) portablemc (sabit sürüm, ayrı sanal ortam)
$venv = Join-Path $work 'pmc'
if (-not (Test-Path (Join-Path $venv 'Scripts\portablemc.exe'))) {
    & $pyExe @pyArgs -m venv $venv
    & (Join-Path $venv 'Scripts\python.exe') -m pip install -q 'portablemc==5.0.6'
    if ($LASTEXITCODE -ne 0) { throw "portablemc kurulamadi" }
}

# 5) Ölç + karşılaştır
$modArgs = @(); Get-ChildItem $mods -Filter *.jar | ForEach-Object { $modArgs += @('--mod', $_.FullName) }
Write-Host "== Olcum: $Rounds tur x 2 surum (her acilis ~2,5 dk). Bilgisayari kullanmayin."
& $pyExe @pyArgs $gate run --main-dir (Join-Path $work 'mc') --portablemc (Join-Path $venv 'Scripts\portablemc.exe') `
    --variant "base=$baseJar" --variant "head=$headJar" --bench $benchJar.FullName @modArgs `
    --rounds $Rounds --resolution $Resolution --out $results
& $pyExe @pyArgs $gate compare --base (Join-Path $results 'base') --head (Join-Path $results 'head') --tolerance $Tolerance `
    --report (Join-Path $results 'report.md') --json (Join-Path $results 'summary.json') `
    --note "Onceki: $($baseSha.Substring(0,7)) ($Base) | Yeni: bu klasor | Bu bilgisayarin ekran karti, gercek FPS."
$code = $LASTEXITCODE
$ErrorActionPreference = 'Continue'
Remove-BaseSrc
& git -C $root worktree prune
Write-Host "Rapor: $(Join-Path $results 'report.md')"
exit $code
