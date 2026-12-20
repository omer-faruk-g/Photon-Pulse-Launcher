# Dünya Devri (World Handoff) — protokol `pplhandoff/1`

PPL 7.7.0 ile bir tek oyunculu dünya, PC'deki PPL ile telefondaki PPL (Android) arasında aynı Wi-Fi üzerinden taşınır.
Bulut, hesap ya da internet gerekmez. Eski kopya asla silinmez: önce yedeklenir.

## Akış

| Yön | PC'de | Telefonda |
| --- | --- | --- |
| PC → telefon | Galeri ve Dünyalar → dünya → **Telefona gönder** (QR açılır) | Dünyalar → **Bilgisayardan al** → QR'ı okut |
| Telefon → PC | Galeri ve Dünyalar → **Telefondan al** (QR açılır) | Dünya → **Bilgisayara gönder** → QR'ı okut |

QR okunmazsa telefonda adres (`192.168.x.y:port`) ve kod (`ABCD-EFGH-...`) elle yazılabilir.

## QR içeriği

```
ppl://devir?m=<send|receive>&h=<PC yerel IPv4>&p=<port>&t=<kod>&v=<MC sürümü>&n=<dünya klasörü>
```

* `m=send`: PC dünyayı gönderir (telefon indirir). `m=receive`: PC dünyayı bekler (telefon yükler).
* `h` yalnızca özel/yerel ağ adresi olabilir (10/8, 172.16/12, 192.168/16, 100.64/10, 127/8, 169.254/16); internet adresi reddedilir.
* `p` 1024–65535. `t` 26 karakter, alfabe `ABCDEFGHJKLMNPQRSTUVWXYZ23456789` (130 bit, I/O/0/1 yok).
* `n` ve `v` yüzde kodlamalı (UTF-8). Bozuk kodlama olan adres reddedilir.

## HTTP uçları (PC sunucusu)

Her istekte kod `X-PPL-Token: <kod>` başlığıyla ya da `?t=<kod>` ile gönderilir. Yanlış kod: `403`. 10 yanlış denemede
sunucu kapanır. Sunucu 15 dakika sonra ya da ilk başarılı aktarımda kapanır.

* `GET /ppl/devir/info` → `{"ok":true,"proto":1,"mode":"send","name":"Survival1","version":"1.21.7","bytes":123,"sha256":"…"}`
* `GET /ppl/devir/world.zip` (yalnız `send`) → zip gövdesi, `X-PPL-Sha256` ve `Content-Length` başlıklarıyla.
* `PUT /ppl/devir/world.zip` (yalnız `receive`) → gövde zip, `Content-Length` (≤ 3,9 GB) ve `X-PPL-Sha256` zorunlu.
  Özet tutmazsa `400` (sunucu beklemeye devam eder), içe aktarma hatasında `422`, başarıda `{"ok":true,"folder":"…"}`.

## Zip biçimi

Tek kök klasör (dünya klasörü) ve içinde `level.dat`. `session.lock` eklenmez. Yol dışına çıkan girdiler (`..`, mutlak
yol) reddedilir. PC'nin yedek zip'iyle (photonpulse/backups) aynı biçimdir.

## İçe aktarma

Gelen dünya `saves/` altına açılır. Aynı klasör adlı (ya da aynı `LevelName`'li) bir dünya zaten varsa:

1. Eski hâli `photonpulse/backups/devir-oncesi-…zip` olarak yedeklenir,
2. `.ppl_trash/` klasörüne taşınır,
3. Yeni gelen dünya onun klasör adıyla yerine konur.

Böylece dünya "kaldığın yerden" devam eder ve eski hâli kaybolmaz.

## Güvenlik notu

Trafik şifrelenmez (ev ağı içinde; dünya dosyası gizli veri değildir). Bütünlüğü SHA-256 korur, yetkiyi tek kullanımlık
130 bitlik kod. Kod yalnızca PC ekranındaki QR'da ve PPL penceresinde görünür. Windows güvenlik duvarı ilk seferde
sorabilir: yalnızca "Özel ağlar" için izin ver.
