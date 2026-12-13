# PPL güvenlik notları (v6.2.0, v6.4.0)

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

## v6.4.0 denetimi (v6.3 yenilikleri)

v6.3 ile gelen PPL Guard (pplg), karantina, LAN Fair-Play, çok çekirdekli culling (`cull_mt`), donanım profili ve
Pro Client arayüzü denetlendi; v6.2 yüzeyleri (yollar, indirme, komutlar, bellek, jetonlar, TLS) yeniden tarandı ve
v6.2 testleri yeniden çalıştırıldı.

- **Çok çekirdekli culling**: işçi iş parçacığı paylaşılan işi kilitsiz okuyordu; geç uyanan bir işçi, bir sonraki
  çağrının blok sayacıyla bir önceki çağrının (serbest kalmış olabilecek) maske tamponuna yazabiliyordu. İş artık kilit
  altında kopyalanır, `run()` işe katılan her işçi çıkmadan dönmez ve yeni iş başlatmaz. `cull_test` [5] ve [6]
  (20000 tur, tampon değişimi, koruma baytları) eski kodda başarısız, yenisinde geçer; ThreadSanitizer temiz.
- **PPL Guard bulguları**: Defender/ClamAV çıktısı metindir ve Linux'ta dosya adı satır sonu içerebilir (sahte
  `<yol>: X FOUND` satırı). pplg hedef dışı, mutlak olmayan, sıradan dosya olmayan yolları atar; launcher da bulguyu
  yalnızca tarama hedefinin içindeyse kabul eder ve Karantinaya Al / Sil'den hemen önce yolun hedefte, sembolik bağ
  olmayan sıradan bir dosya olduğunu yeniden denetler.
- **Karantina**: okuma hatası ya da eksik kopya başarı sayılmaz, asıl dosya silinmez. Geri Yükle göreli yolu reddeder,
  hedefte (boşa çıkmış olsa da) sembolik bağ varsa yazmaz, önce geçici dosyaya çözüp SHA-256'yı karşılaştırır.
- **pplg alt süreçleri**: Windows komut satırı `CommandLineToArgvW` kurallarıyla tırnaklanır (sondaki `\` sonraki
  argümanı, örneğin `-DisableRemediation`'ı yutamaz). Alt süreç çıktısı 32 MB, launcher'ın okuduğu tek JSON satırı
  1 MB ile sınırlı. Launcher hedefleri `--` ayırıcısından sonra verir. VirusTotal bağlantısı yalnızca 64 haneli
  onaltılık özetle açılır.
- **Fair-Play**: konuk yalnızca tam 16 baytlık nonce'u imzalar (kötü niyetli sunucu boş nonce ile istemciyi
  istisnaya düşüremez). Dünya sahibi kanonik listeyi ayrıştırır: en çok 1024 mod, kimlikler `[a-z0-9_.-]{1,64}`,
  sıralı ve tekrarsız, son satır `jar:` + boş ya da 64 hex; değilse bağlantı reddedilir. Bekleyen nonce'lar en çok
  256 kayıtlık, 60 saniyelik, tek kullanımlık bir defterde tutulur ve yapılandırmada kopan konuğunki hemen silinir.
  Hareket denetimi NaN/sonsuz değerle susturulamaz.
- **Bilinen sınırlar**: Fair-Play bir sunucu nonce gönderirse mod kimliklerini o sunucuya söyler (Fabric zaten
  kayıtlı kanal adlarını her sunucuya bildirir; sürüm ve dosya yolu gönderilmez). libyara pe/elf modülleriyle derlenir
  ama PPLG kuralları hiçbir modül içe aktarmaz (testle denetlenir), yani bu ayrıştırıcılar taranan veriye dokunmaz;
  pplg zaten ayrı bir süreçtir ve motorla kod paylaşmaz. Donanım profili ve Pro Client arayüzü dışarıdan girdi
  almaz (yalnızca yerel donanım bilgisi ve sabit değerler).

## Testler

- `launcher/tests/security_test.cpp`: kötü yol, sembolik bağ, sahte özet, zararlı kısa komut, JVM bayrağı,
  yönlendirme ve alan sabitleme, UPnP SSRF, maskeleme, zip bombası ve JSON uç durumları.
- `native/tests/ring_test.cpp`, `mod/core` `SafeNetTest`, `server/test/hub.test.js`.
- v6.4: `launcher/tests/guard_test.cpp` (hedef dışı bulgu, `..`, sembolik bağ, değiştirilmiş karantina kopyası),
  `pplg/tests/pplg_test.cpp` (sahte clamscan satırı, Windows tırnaklama, kurallarda `import` yok),
  `native/tests/cull_test.cpp` [5] [6], `mod/core` `FairPlayTest` (nonce, biçim dışı liste, defter sınırı, NaN).
  Yarış denetimi: `g++ -std=c++17 -O1 -g -fsanitize=thread -mavx2 -mfma -pthread -I native/src
  native/tests/cull_test.cpp native/src/cull_mt.cpp native/src/cull_scalar.cpp native/src/cull_avx2.cpp`.
- Android `ppl-core` `SecurityTest`, PPL-Catalog `scripts/test/catalog.test.mjs`.

Bir güvenlik açığı bulursan lütfen herkese açık issue yerine depo sahibine özel olarak bildir.
