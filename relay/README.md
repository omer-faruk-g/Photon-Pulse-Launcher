# PPL Röle / PPL Relay (Cloudflare Worker + Durable Object)

Lets a friend join a Minecraft LAN world over the internet with a short invite code (`PPL-XXXX-XXXX-XXXX-XXXX`),
without port forwarding, UPnP, a public IP or a rented server. Works behind CGNAT and on mobile data. Nobody sees the
host's IP address. Protocol: [docs/ppl-relay.md](../docs/ppl-relay.md).

The launcher uses `https://ppl-relay.ppl-build-bridge.workers.dev` unless `launcher.json` has `"relayUrl"`.

## Deploy (free Workers plan is enough)

```
cd relay
npx wrangler login          # once, same Cloudflare account as bridge/
npx wrangler deploy         # prints https://ppl-relay.<account>.workers.dev
```

No secrets and no KV namespace are needed. The Durable Object class is SQLite-backed, which the free plan requires.

## Free plan budget

100 000 requests/day; incoming WebSocket messages count 20:1, outgoing ones are free. The launcher coalesces TCP reads
(2 ms steps, at most 10 ms), so one playing friend costs about 40-45 incoming messages per second (measured with a real
1.21.4 server and a bot): roughly 13 player-hours per day. An idle shared world costs nothing (hibernation). When the
daily limit is reached Cloudflare refuses new connections until 00:00 UTC; the launcher shows a clear message and the
"Direct (UPnP)" option still works.

## Test

`npm test` starts `wrangler dev` (local Workers runtime, no account) and checks host/guest/accept, piping, close
propagation, wrong code, wrong key and the guest limit. For the launcher side: `relay_test http://127.0.0.1:<port>`.

---

## Türkçe

Arkadaşın, LAN'a açtığın dünyaya kısa bir davet koduyla internetten katılır. Port açmak, UPnP, statik IP ya da
kiralık sunucu gerekmez. CGNAT ve mobil veri arkasında da çalışır, IP adresin kimseye görünmez.

Kurulum: `cd relay`, `npx wrangler login` (bridge/ ile aynı Cloudflare hesabı), `npx wrangler deploy`. Gizli anahtar
gerekmez. Ücretsiz plan günde yaklaşık 13 oyuncu-saat taşır; dolunca 00:00 UTC'ye kadar yeni bağlantı açılmaz,
"Doğrudan (UPnP)" seçeneği yine çalışır.
