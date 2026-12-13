# PPL build bridge (Cloudflare Worker)

The website's **Live Build & Download** button talks to this small Worker. The Worker:

1. starts `.github/workflows/on-demand-build.yml` (or reuses a build of the same commit from the last 23 hours),
2. reports progress while GitHub Actions compiles and tests the launcher, PPL Guard, the native engine and the mod,
3. redirects the browser to GitHub's short-lived signed download URL of the finished artifact.

The GitHub token lives only in the Worker's secrets. The browser never sees it. Build files exist only as a workflow
artifact that GitHub deletes after one day: nothing is committed and nothing is attached to a Release.

Limits: 2 new builds per network per hour (IP stored only as a daily-salted SHA-256 hash for 1 hour), at most 3 builds
at the same time, optional Cloudflare Turnstile bot check.

## One-time setup (about 10 minutes)

1. **GitHub token.** github.com > Settings > Developer settings > Fine-grained tokens > Generate new token.
   Repository access: *Only select repositories* > `Photon-Pulse-Launcher`. Permissions: *Actions: Read and write*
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

Until `bridgeUrl` is set, the website shows "coming soon" and links to the build-from-source guide.

## Test

`node test/worker.test.mjs` runs the Worker against a fake GitHub API (no network, no account).

---

# PPL derleme köprüsü (Cloudflare Worker)

Web sitesindeki **Canlı Derle ve İndir** butonu bu küçük Worker ile konuşur. Worker; aynı commit'in son 23 saatteki
derlemesini yeniden kullanır ya da `on-demand-build.yml` iş akışını başlatır, ilerlemeyi bildirir ve bitince tarayıcıyı
GitHub'ın kısa ömürlü imzalı indirme adresine yönlendirir. GitHub token'ı yalnızca Worker'ın gizli değişkenlerinde durur.
Derleme dosyaları yalnızca GitHub'ın bir gün sonra sildiği bir iş akışı artifact'ı olarak bulunur.

Kurulum adımları yukarıdaki İngilizce bölümle aynıdır: yalnızca bu depoya *Actions: Read and write* izni veren ince ayarlı
token, ücretsiz Cloudflare hesabı, `wrangler deploy`, sonra Worker adresini `docs/assets/js/config.js` içindeki
`bridgeUrl` alanına yazmak.
