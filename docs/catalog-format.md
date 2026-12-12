# PPL Katalog Pazarı biçimi (v4.1) / Catalog Market format

Katalog deposu: [omer-faruk-g/PPL-Catalog](https://github.com/omer-faruk-g/PPL-Catalog). Depo yalnızca JSON tutar,
hiçbir ikili dosya (.jar/.exe/.dll/.so) barındırmaz. Launcher tarafı: `launcher/src/catalog*.cpp`, `page_market.cpp`,
`ui_packwiz.cpp`. Bot tarafı: katalog deposundaki `scripts/lib/*.mjs`. İki taraf aynı kuralları uygular ve aynı
manifesti bayt bayt aynı yazar; kurallardan biri değişirse ikisi birlikte değişmelidir.

## Güven zinciri / Chain of trust

1. `catalog-index.json` her paketin manifest yolunu, bayt sayısını ve **SHA-256**'sını taşır (bot dosya baytlarından hesaplar).
2. Launcher manifesti indirir; boyut ve SHA-256 index'le tutmazsa reddeder (jsDelivr eski kopya verirse diğer kaynak denenir).
3. Manifest her jar için `cdn.modrinth.com` adresi, boyut, SHA-1, SHA-512 ve SHA-256 taşır. Launcher dördünü de denetler.

Modrinth `version_files` uç noktası yalnızca `sha1` ve `sha512` kabul eder. Bu yüzden eşleştirme SHA-512 ile yapılır;
SHA-256 ek bir denetimdir ve bot tarafından jar indirilerek hesaplanır.

## catalog-index.json

```json
{"format": "ppl-catalog/1", "updated": "2026-12-20T10:00:00Z",
 "packs": [{"id": "pvp-boost-gamer42", "name": "PvP Boost", "author": "gamer42", "tag": "pvp", "mc": "1.21.8",
   "loader": "fabric", "mods": 14, "bench": {"avgFps": 412, "low1Fps": 198, "gpu": "RTX 3060"},
   "manifest": "packs/pvp-boost-gamer42.pplpack.json", "sha256": "…", "bytes": 4870,
   "updated": "2026-12-19", "status": "ok"}]}
```

- `tag`: `pvp` | `survival` | `smp` | `lowend` | `mobile`
- `status`: `ok` | `broken` (haftalık kontrolde Modrinth'ten silinmiş bir sürüm bulundu; launcher Kur'u kapatır)
- `bench` isteğe bağlıdır ve yapımcının beyanıdır (doğrulanamaz).
- Index en çok 512 KB. Geçersiz kayıtlar launcher tarafından atlanır.

## packs/&lt;id&gt;.pplpack.json (ppl-pack/1)

```json
{
  "format": "ppl-pack/1",
  "id": "pvp-boost-gamer42",
  "name": "PvP Boost",
  "author": "gamer42",
  "description": "",
  "tag": "pvp",
  "mc": "1.21.8",
  "loader": "fabric",
  "loaderVersion": "",
  "settings": {"xmxMb": 4096, "hud": {"fps": true, "cps": true, "ping": false, "zoom": true, "zoomKey": "C", "zoomFactor": 4.00}, "quick": [{"key": "F6", "cmd": "/spawn"}]},
  "bench": {"avgFps": 412.0, "low1Fps": 198.0, "gpu": "RTX 3060"},
  "mods": [
    {"name": "Sodium", "project": "AANobbMI", "version": "Ab12Cd34", "file": "sodium-fabric-0.7.3+mc1.21.8.jar", "url": "https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/sodium-fabric-0.7.3%2Bmc1.21.8.jar", "size": 1234567, "sha1": "…", "sha512": "…", "sha256": "…"}
  ]
}
```

Kurallar / Rules:

| Alan | Kural |
| --- | --- |
| `id` | `[a-z0-9-]`, 3-64, baş ve sonda `-` yok. Bot `<ad>-<github kullanıcısı>` üretir |
| `name` | 1-40 bayt, kontrol karakteri yok |
| `mc`, `loaderVersion` | `[0-9a-z.-]`, 1-32 |
| `loader` | `fabric` ya da `quilt` |
| `settings.xmxMb` | 1024-16384 |
| `settings.hud.zoomFactor` | 1.5-50 |
| `settings.quick` | en çok 9; `cmd` `/` ile başlar, 2-101 bayt; `key` boş ya da geçerli tuş adı |
| `mods` | 1-150; aynı dosya adı ya da SHA-512 iki kez yok; `hybridengine*` yok |
| `mods[].url` | tam olarak `https://cdn.modrinth.com/data/<proje 8>/versions/<sürüm 8>/<dosya>`; dosya yüzde kodlu olabilir, çözülünce `file` ile aynı olmalı. Başka alan adı, `http`, port, kullanıcı bilgisi, sorgu ya da `..` yok |
| `mods[].file` | `[A-Za-z0-9._+-]`, 1-128, `.jar` ile biter, `.` ile başlamaz, `..` içermez |
| `mods[].size` | 1 bayt - 256 MB |
| manifest | en çok 96 KB |

Her mod satırı `sha1` ve `sha512` taşıdığı için manifest kayıpsız olarak `modrinth.index.json` (mrpack) biçimine
çevrilebilir. HybridEngine jar'ı manifeste girmez; launcher kendi derlenmiş motorunu `<.minecraft>/photonpulse/engine/`
klasöründen ekler.

## Gönderim kodu (PPLPACK1)

Issue formuna giden kısa metin. Satır tabanlıdır, `;` kullanılmaz:

```text
PPLPACK1
name=PvP Boost
tag=pvp
mc=1.21.8
loader=fabric
xmx=3072
hud=fps,cps,zoom
zoom=V 6.00
q=F6 /spawn
q=- /home
desc=Hafif PvP paketi
bench=412.0 198.0 RTX 3060
v=AANobbMI/Ab12Cd34/3f9a1c0d2e4b5a6c
```

`v=<proje>/<sürüm>/<SHA-512'nin ilk 16 hanesi>`. Bot sürümü Modrinth API'den çözer, proje kimliğinin, Minecraft
sürümünün ve yükleyicinin tuttuğunu denetler, dosyayı indirip boyut + SHA-1 + SHA-512'yi Modrinth'in değerleriyle
karşılaştırır ve SHA-256'yı kendisi hesaplar. Yapımcı alanı her zaman Issue'yu açan GitHub kullanıcısıdır.
Adres 6.000 karakteri aşarsa launcher kodu panoya kopyalar ve formu boş açar.

## Launcher davranışı

- Index en fazla 10 dakikada bir, yalnızca Katalog Pazarı açıkken çekilir: önce `raw.githubusercontent.com`, olmazsa
  `cdn.jsdelivr.net`, ikisi de olmazsa `<.minecraft>/photonpulse/catalog/index.json` kopyası.
- Kurulum yeni bir kategori açar (`catalogId`, `catalogSha256`, `catalogPending` launcher.json'da), manifesti
  `<kategori>/catalog.pplpack.json` olarak saklar, jar'ları en çok 4 paralel bağlantıyla `<kategori>/mods/.ppl_dl/`
  altına indirir, doğrulayıp `<kategori>/mods/` içine taşır ve SHA-256'ları `approvedMods` listesine ekler.
- Yarıda kalan kurulum Katalog Pazarı'nda "Kurulumu tamamla / Sil" olarak görünür.
- Oyun açıkken sayfa ağa çıkmaz ve çizim yapmaz; Kur ve Katalog için Paketle kapalıdır.
