# pplrelay/1 — PPL Röle protokolü

Sunucu: `relay/worker.js` (Cloudflare Worker + Durable Object `Room`, oda başına bir nesne, adı davet kodu).
İstemci: `launcher/src/relay.*` + `wsclient.*` (masaüstü), `ppl-core` `relay/` (Android).

## Davet kodu

16 karakter, alfabe `ABCDEFGHJKLMNPQRSTUVWXYZ23456789` (32 simge, 0/O/1/I yok) = 80 bit, Worker'da
`crypto.getRandomValues` ile üretilir. Gösterim `PPL-XXXX-XXXX-XXXX-XXXX`; girişte `PPL`, `ppl:`, tire, boşluk ve
küçük harf kabul edilir. Arkadaş sunucusuna duyurulan adres `ppl:KOD`.

## Uç noktalar

| İstek | Kim | Sonuç |
|---|---|---|
| `GET /v1/host` (WebSocket) | dünya sahibi, denetim bağlantısı | ilk ileti `{"t":"hello","proto":"pplrelay/1","code","key"}` |
| `GET /v1/room/<kod>` (düz HTTP) | konuk, oyunu açmadan önce | 200 oda açık, 404 yok |
| `GET /v1/join/<kod>` (WebSocket) | konuk, her TCP bağlantısı için bir tane | 404 oda yok, 429 dolu (8); dünya sahibine `{"t":"open","id":N}` |
| `GET /v1/accept/<kod>/<id>?k=<key>` (WebSocket) | dünya sahibi, `open`'a yanıt | 403 yanlış anahtar, 410 konuk gitti; konuğa `{"t":"ready"}` |

`ready`'den sonra eşin her ikili (binary) iletisi değiştirilmeden karşıya iletilir. Metin iletileri veri
bağlantılarında yok sayılır. Denetim bağlantısında `ping` metnine Cloudflare `pong` der (nesne uyanmaz); launcher
25 sn'de bir gönderir.

Kapanış: bir veri bağlantısı kapanınca eşi de kapanır. Denetim bağlantısı kapanınca oda biter, tüm bağlantılar
kapanır ve kod geçersiz olur.

## İstemci davranışı

- Konuk 127.0.0.1'de rastgele bir port dinler (yalnızca bu bilgisayar). Oyun `--quickPlayMultiplayer 127.0.0.1:port`
  ile başlar. Her kabul edilen TCP bağlantısı için `join`, sonra `ready` beklenir (15 sn), sonra boru.
- Dünya sahibi `open` gelince 127.0.0.1:<LAN portu>'na TCP açar ve `accept` WebSocket'ini bağlar.
- TCP -> WebSocket: ilk okumadan sonra 2 ms'lik adımlarla en çok 10 ms ya da 48 KB birleştirilir (tek paket ~2 ms
  gecikir, ücretsiz planda ileti sayısı düşer).
- Minecraft protokolü ve Microsoft hesaplı dünyalarda oyunun kendi şifrelemesi değişmeden geçer. Röle içeriği okumaz,
  saklamaz.
