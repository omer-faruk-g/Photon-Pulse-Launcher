# PPL build bridge (Cloudflare Worker)

The website's **Live Build & Download** button talks to this small Worker. The Worker:

1. starts `.github/workflows/on-demand-build.yml` (or reuses a build of the same commit from the last 23 hours):
   Windows and Linux in this repository, Android (APK) in
   [PPL-Android](https://github.com/omer-faruk-g/PPL-Android), which has a workflow with the same name,
2. reports progress while GitHub Actions compiles and tests the launcher, PPL Guard, the native engine and the mod
   (or, for Android, the HybridEngine jar and the APK),
3. redirects the browser to GitHub's short-lived signed download URL of the finished artifact.

**Ready-made builds (no waiting).** A Cloudflare cron (`[triggers]` in `wrangler.toml`, 21:00 UTC = 00:00 Istanbul)
starts `warm-builds.yml` in both repositories every night, and `warm-builds.yml` also runs as soon as a new version
lands on `main`. Those builds keep their files for 3 days. The website's download buttons point at
`GET /get?platform=windows|linux|macos|android`, which redirects straight to the newest finished build (or, before the
very first build exists, to the build page, which starts one). `GET /latest` also returns `version`, `built` and
`expires` for the text under each button.

The GitHub token lives only in the Worker's secrets. The browser never sees it. Build files exist only as a workflow
artifact that GitHub deletes after one day (visitor builds) or three days (nightly and new-version builds): nothing is
committed and nothing is attached to a Release.

Limits: 2 new builds per network per hour (IP stored only as a daily-salted SHA-256 hash for 1 hour), at most 3 builds
at the same time across both repositories, optional Cloudflare Turnstile bot check.

## One-time setup (about 10 minutes)

1. **GitHub token.** github.com > Settings > Developer settings > Fine-grained tokens > Generate new token.
   Repository access: *Only select repositories* > `Photon-Pulse-Launcher` and `PPL-Android`.
   Permissions: *Actions: Read and write*
   (Metadata: Read is added automatically). Nothing else.
2. **Cloudflare account** (free plan is enough), then on a computer with Node.js:
   ```
   cd bridge
   npx wrangler login
   npx wrangler kv namespace create RATE        # copy the id into wrangler.toml
   npx wrangler secret put GH_TOKEN             # paste the token from step 1
   npx wrangler secret put IP_SALT              # paste any long random string
   npx wrangler deploy                          # prints https://ppl-build.<account>.workers.dev
   ```
3. **Optional bot check.** Cloudflare dashboard > Turnstile > Add widget for your site domain.
   `npx wrangler secret put TURNSTILE_SECRET` with the secret key, and put the site key in
   `docs/assets/js/config.js` as `turnstileSiteKey`.
4. **Connect the website.** Put the Worker URL in `docs/assets/js/config.js` as `bridgeUrl` and push. If you use a
   custom domain for the site, add it to `ALLOWED_ORIGINS` in `wrangler.toml` and deploy again.

5. **Optional, Android: stable signing key.** Without it every APK is signed with a new throw-away key, so a newer
   APK does not install over an older one (Android asks to uninstall first). To fix that once, run
   `tools/make_debug_keystore.sh` in PPL-Android on your own computer, then add the file as a repository secret:
   PPL-Android > Settings > Secrets and variables > Actions > New secret `PPL_DEBUG_KEYSTORE_B64` with the output of
   `base64 -w0 ZalithLauncher/ppl_debug.jks`. Keep the .jks file private and never commit it.

Until `bridgeUrl` is set, the website shows "coming soon" and links to the build-from-source guide.

## Test

`node test/worker.test.mjs` runs the Worker against a fake GitHub API (no network, no account).

---

# PPL derleme köprüsü (Cloudflare Worker)

Web sitesindeki **Canlı Derle ve İndir** butonu bu küçük Worker ile konuşur. Worker; aynı commit'in son 23 saatteki
derlemesini yeniden kullanır ya da `on-demand-build.yml` iş akışını başlatır, ilerlemeyi bildirir ve bitince tarayıcıyı
GitHub'ın kısa ömürlü imzalı indirme adresine yönlendirir. GitHub token'ı yalnızca Worker'ın gizli değişkenlerinde durur.
Derleme dosyaları yalnızca GitHub'ın bir gün (ziyaretçi derlemesi) ya da üç gün (gece ve yeni sürüm derlemesi)
sonra sildiği bir iş akışı artifact'ı olarak bulunur. Her gece 00:00'da (İstanbul) Cloudflare zamanlayıcısı iki depoda
`warm-builds.yml`'i başlatır, yeni sürüm main'e gelince de hemen derlenir. Sitedeki İndir butonları `GET /get` ile en
yeni bitmiş derlemeyi beklemeden indirir.

Android (APK) derlemesi PPL-Android deposundaki aynı adlı iş akışında yapılır.

Kurulum adımları yukarıdaki İngilizce bölümle aynıdır: yalnızca `Photon-Pulse-Launcher` ve `PPL-Android` depolarına
*Actions: Read and write* izni veren ince ayarlı token, ücretsiz Cloudflare hesabı, `wrangler deploy`, sonra Worker adresini `docs/assets/js/config.js` içindeki
`bridgeUrl` alanına yazmak. İsteğe bağlı 5. adım: APK'ların birbirinin üzerine kurulabilmesi için PPL-Android'e
`PPL_DEBUG_KEYSTORE_B64` gizli değişkeni olarak sabit bir imza anahtarı eklemek (yoksa her APK yeni bir anahtarla
imzalanır ve eski uygulama önce kaldırılmalıdır).
