# Modpack manifest yardimcisi (dot-source): Write-ModpackManifest <klasor>
# <klasor> altindaki mods/*.jar ve config/** dosyalari icin SHA-256 + boyut iceren manifest.json yazar.
# Bicim launcher (launcher/src/modpack.cpp) ve mod (pack/ModpackLock.java) ile ortak:
#   { "version": 1, "files": [ { "path": "mods/x.jar", "sha256": "...", "size": 123, "seed": false }, ... ] }
# seed: mod her acilista dosyayi yeniden yaziyor (Properties.store tarih yorumu); yalnizca eksikse geri yazilir.
$SeedFiles = @('config/packetfixer.properties')

function Write-ModpackManifest([string]$Dir) {
    $items = @()
    foreach ($sub in 'mods', 'config') {
        $base = Join-Path $Dir $sub
        if (-not (Test-Path $base)) { continue }
        $files = if ($sub -eq 'mods') { Get-ChildItem $base -File -Filter '*.jar' } else { Get-ChildItem $base -File -Recurse }
        foreach ($f in $files) {
            $rel = $sub + '/' + $f.FullName.Substring($base.Length + 1).Replace('\', '/')
            $items += [ordered]@{ path = $rel; sha256 = (Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower(); size = $f.Length
                                  seed = ($SeedFiles -contains $rel) }
        }
    }
    $json = [ordered]@{ version = 1; files = $items } | ConvertTo-Json -Depth 4
    [IO.File]::WriteAllText((Join-Path $Dir 'manifest.json'), $json, (New-Object Text.UTF8Encoding $false))
    $items.Count
}
