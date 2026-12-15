# Otomatik güncelleme / Automatic updates (v6.5.0)

## 🇹🇷 Türkçe

PPL v6.5.0'dan itibaren launcher kendini günceller (Windows, Linux x86_64 ve Android). Eski sürümlerde bu kod
olmadığı için v6.5.0 bir kez elle kurulmalıdır. macOS'ta (v7.0) launcher kendini değiştirmez: yeni sürümü bildirir ve
indirme sayfasını açar (.app paketi imzalı, Gatekeeper'ı yeniden tetiklememek için).

Proje kuralı değişmedi: derlenmiş dosya (exe, jar, apk) ne depoda ne de Releases'ta durur. Güncelleyici sitedeki
"Canlı derleme" ile aynı yolu kullanır:

1. `raw.githubusercontent.com` üzerinden `main` dalındaki sürüm okunur (masaüstü: `launcher/src/launch.h`
   `kLauncherVersion`, Android: `ZalithLauncher/gradle.properties` `launcher_version_code`). Yeni değilse biter.
2. Köprü (`bridge/worker.js`) `GET /latest` ile son başarılı derlemeyi verir. Yoksa launcher `POST /build` ile
   derlemeyi başlatır; köprü aynı commit'in 23 saat içindeki derlemesini yeniden kullanır, IP başına saatte 2 ve en
   çok 3 eşzamanlı derleme sınırı geçerlidir. Derleme sürerken `GET /build/<id>` ile beklenir.
3. Doğrulama köprüden bağımsızdır: launcher `api.github.com`'dan run'ın bu deponun `on-demand-build.yml`'i olduğunu,
   `main` dalında ve başarılı olduğunu denetler, Package işinin `SHA256` notlarından parmak izlerini ve run'ın
   commit'indeki sürümü okur. Zip köprüden indirilir; içindeki her dosya bu parmak izleriyle karşılaştırılır, tutmayan
   güncelleme atılır.
4. Masaüstü: dosyalar veri klasöründe `update/staged/` altında bekler. Launcher bir sonraki açılışta (ya da
   "Yeniden başlat ve güncelle" ile) pencere açılmadan `HybridLauncher(.exe)`, `pplg(.exe)` ve
   `<mcDir>/photonpulse/engine/hybridengine-<sürüm>.jar` dosyalarını değiştirir ve yeni sürümü başlatır. Bir dosya
   yazılamazsa öncekiler geri alınır. Oyun açıkken indirme yapılmaz. Kapatmak için Ayarlar > Genel > Güncellemeler
   ya da `launcher.json` içinde `"autoUpdate": false`. Günlük: veri klasöründe `update.log`.
5. Android: Wi-Fi gibi ölçülmeyen ağda otomatik indirir, mobil veride "İndir" dokunuşu bekler. Kurulum Android'in
   kendi onay ekranıyla yapılır. İndirilen APK'nın imza anahtarı kurulu uygulamayla aynı değilse kurulum önerilmez:
   bunun için PPL-Android deposunda `PPL_DEBUG_KEYSTORE_B64` sırrı tanımlı olmalıdır (yoksa her derleme ayrı anahtar
   alır ve üzerine kurulamaz).

Test: `HybridLauncher --update-check` (tek denetim + indirme) ve `--update-apply` (hazır güncellemeyi kurar,
başlatmaz). `PPL_UPDATE_BRIDGE`, `PPL_UPDATE_API`, `PPL_UPDATE_RAW` yerel sahte sunucu için; `PPL_NO_UPDATE=1`
açılışta kurulumu atlar.

## 🇬🇧 English

From v6.5.0 the launcher updates itself (Windows, Linux x86_64 and Android). Older versions have no updater, so
v6.5.0 has to be installed by hand once. On macOS (v7.0) the launcher does not replace itself: it reports the new
version and opens the download page (the .app bundle is signed; replacing it would trigger Gatekeeper again).

No compiled file is stored in the repository or in Releases. The updater uses the same path as the website's live
build: it reads the version on `main` from raw.githubusercontent.com, asks the bridge for the latest successful
on-demand build (or starts one), verifies the run and its SHA-256 fingerprints directly on api.github.com (not through
the bridge), downloads the zip through the bridge and rejects any file whose fingerprint does not match. Desktop
applies the update on the next start before the window opens and rolls back if a file can not be written. Android
downloads on unmetered networks, installs through the system confirmation screen and only offers an APK signed with
the same key as the installed app.
