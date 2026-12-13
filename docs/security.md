# PPL güvenlik notları (v6.2.0)

Bu belge v6.2.0 güvenlik denetiminin sonucunu ve launcher, motor, mod, Android istemcisi ve PPL-Catalog
doğrulayıcısının uyduğu kuralları özetler. Şüpheli girdi düzeltilmez, reddedilir.

## Dosya yolları (Zip Slip / yol aşımı)

- Dışarıdan gelen her dosya adı `safe_name` (launcher `secure.cpp`, Android `Security.safeName`) süzgecinden geçer:
  boş değil, en çok 255 bayt, `/ \ : * ? " < > |` ve kontrol karakteri yok, `.` / `..` değil, nokta ya da boşlukla
  bitmez, Windows aygıt adı (`CON`, `NUL`, `COM1` ...) değil.
- Göreli yollar (`.mrpack`, modpack manifesti, sürüm JSON'undaki kitaplık ve runtime yolları) `safe_rel_path` ile
  parça parça denetlenir: mutlak yol, `C:` sürücü öneki, `\` ile başlayan yol ve `..` reddedilir.
- Yazmadan önce hedef `path_within` ile kök klasörün içinde mi diye (sembolik bağlar çözülerek) yeniden denetlenir.
  Var olan bir sembolik bağın üzerine yazılmaz.
- Jar tarayıcı zip bombasına karşı sınırlıdır: girdi en çok 64 MB açılır, açılan boyut beyan edilene eşit olmalı,
  jar en çok 512 MB, iç içe jar en çok 256.

## Ağ

- Tüm yönlendirmeler elle izlenir: en çok 5 adım, https'ten http'ye düşüş yok, http yalnızca localhost ve özel IPv4
  adresleri için. Başka bir alana geçen adımda `Authorization` ve `X-PPL-Device` başlıkları düşürülür.
- Katalog, mod mağazası ve bağımlılık indirmeleri `modrinth.com` alanına sabitlenmiştir; her yönlendirme adımı da bu
  alanda kalmalıdır. İndirilen jar boyut + SHA-1 + SHA-512 + SHA-256 ile doğrulanır; biri tutmazsa dosya silinir.
- Yanıt gövdeleri sınırlıdır (bellekte 64 MB, dosyada beyan edilen boyut ya da en çok 1 GB). Mod tarafında skin
  listesi 256 KB, skin PNG 64 KB ile sınırlı; PNG çözülmeden önce IHDR boyutu ve içerik özeti denetlenir.
- TLS doğrulaması hiçbir yerde kapatılmaz (WinHTTP varsayılanı, libcurl `SSL_VERIFYPEER=1`/`SSL_VERIFYHOST=2`,
  Java ve Android platform varsayılanı). Android `network_security_config` yalnızca sistem sertifikalarına güvenir ve
  düz metin trafiğini kapatır.
- UPnP: SSDP yanıtındaki `LOCATION` özel bir IPv4 adresi olmalı, `controlURL` aynı makineyi göstermeli; CR/LF içeren
  adres reddedilir (yerel ağdaki bir cihazın launcher'ı başka bir adrese istek atmaya zorlaması engellenir).

## Komutlar

- Oyun ve `--gfx-probe` alt süreci argv dizisiyle başlatılır; kabuk kullanılmaz, `;`, `&&`, `|`, `$()` ve ters tırnak
  özel anlam taşımaz.
- Sürüm JSON'undan gelen JVM argümanları süzülür: `-javaagent`, `-agentpath`, `-agentlib`, `-Xbootclasspath`,
  `-Xrun`, `-Xdebug`, `-XX:OnError`, `-XX:OnOutOfMemoryError`, `-Djava.system.class.loader` ve benzerleri atılır ve
  uyarı olarak gösterilir.
- Katalog paketlerindeki kısa komutlar sunucuda oyuncunun yetkisiyle çalışır. Yönetici, izin, ekonomi, mesaj ve
  yıkıcı komutlar (`/op`, `/execute`, `/lp`, `/pay`, `/msg`, `/give` ...) ve `§` biçim kodları pakette olamaz.
  Kural launcher, Android ve PPL-Catalog doğrulayıcısında aynıdır.

## Jetonlar ve günlükler

- Hesap jetonları ve MineSkin anahtarı `accounts.bin` içinde şifrelidir (Windows DPAPI, Linux ChaCha20-Poly1305).
  `launcher.json` gizli bilgi içermez; eski sürümlerden kalan düz metin MineSkin anahtarı ilk açılışta taşınıp silinir.
- Günlüğe giden her satır maskelenir: `Bearer` jetonları, `--accessToken` değeri, JWT'ler ve `access_token`,
  `refresh_token`, `mineskinKey`, `password` gibi alanlar `***` olur. Android'de Zalith günlükçüsü de aynı maskeyi
  kullanır; uygulama verisi yedeğe ve cihaz aktarımına dahil edilmez.
- Bilinen sınır: Minecraft erişim jetonunu komut satırı argümanı olarak ister; Linux'ta aynı kullanıcının diğer
  süreçleri `/proc/<pid>/cmdline` üzerinden görebilir. Bu, oyunun kendi tasarımından gelir.

## PPL-Catalog

- Bakımcı olmayan katkıcılar yalnızca `packs/*.pplpack.json` ekleyip değiştirebilir; paket silmek, yeniden adlandırmak,
  `scripts/` ya da iş akışlarına dokunmak reddedilir. PR denetimi taban dalın betikleriyle çalışır.
- Bot jar'ı akışla özetler ve beyan edilen boyutun ötesini okumaz.

## Testler

- `launcher/tests/security_test.cpp`: kötü yol, sembolik bağ, sahte özet, zararlı kısa komut, JVM bayrağı,
  yönlendirme ve alan sabitleme, UPnP SSRF, maskeleme, zip bombası ve JSON uç durumları.
- `native/tests/ring_test.cpp`, `mod/core` `SafeNetTest`, `server/test/hub.test.js`.
- Android `ppl-core` `SecurityTest`, PPL-Catalog `scripts/test/catalog.test.mjs`.

Bir güvenlik açığı bulursan lütfen herkese açık issue yerine depo sahibine özel olarak bildir.
