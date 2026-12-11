# PPL friend server API (v3.4) / Arkadaş sunucusu API'si

The launcher talks to a friend server ("hub") for friend requests, invite codes, LAN world notifications and
(v3.5) PPL-to-PPL skins. A small reference server lives in `server/` (Node.js 20+, no dependencies, see below). Set its address in the launcher (*Friends > Friend server*) or in
`launcher.json` as `"friendHub": "https://..."`. Only `https://` is accepted. When it is empty, the local friend
list, invite code generation and LAN sharing still work; only the parts that need two launchers to meet are off.

Launcher kaynağı: `launcher/src/friends.cpp` (`HttpHub`). Sunucu: `server/` (Node.js, bağımlılıksız).

## Authentication

Every launcher has a device id (`fip_<16 hex>`, already used for PhotonChat device links) and a 64-hex device secret,
both stored in the encrypted `accounts.bin`. Every request carries:

```
X-PPL-Device: fip_0123456789abcdef
Authorization: Bearer <64 hex secret>
```

`POST /ppl/v1/register` `{"device","secret","name","pcCodes":["12345"]}` is sent once per launcher session before the first call.
The server binds the secret to the device on first use (trust on first use) and answers `409` if the device is
already bound to a different secret. Servers should store only a hash of the secret.

## Endpoints (all under `/ppl/v1`, JSON bodies, `{"error": "..."}` on failure)

| Method | Path | Body | Response |
|---|---|---|---|
| POST | `/register` | `{"device","secret","name","pcCodes"}` (5-digit codes of linked PhotonChat accounts) | `200` |
| POST | `/friend-requests` | `{"to": "12345@server"}` (PhotonChat address or 5-digit code) | `200` |
| GET | `/friend-requests` | | `{"requests":[{"id","from","fromName"}]}` (incoming) |
| POST | `/friend-requests/{id}/accept` | `{}` | `{"friend":{"id","name","via":"photonchat","pcAddress"}}` |
| POST | `/friend-requests/{id}/decline` | `{}` | `200` |
| POST | `/invites` | `{"hash": "<sha256 hex of the code>", "ttl": 86400}` | `200` |
| POST | `/invites/{hash}/revoke` | `{}` | `200` |
| POST | `/invites/redeem` | `{"code": "<18 chars>"}` | `{"friend":{"id","name"}}` (the code's owner) |
| GET | `/friends` | | `{"friends":[{"id","name","via","addedAt"}]}` — friendships created by the *other* side (accepted request, redeemed invite) so both sides are added automatically |
| POST | `/friends/{id}/remove` | `{}` | `200` |
| POST | `/world` | `{"address":"ip:port","mc":"1.21.7","motd":"..."}` | `200` |
| POST | `/world/clear` | `{}` | `200` |
| GET | `/worlds` | | `{"worlds":[{"owner","ownerName","address","mc","motd","since"}]}` — only worlds of confirmed friends |

### Skins (v3.5)

| Method | Path | Auth | Body / response |
|---|---|---|---|
| PUT | `/skin` | device | `{"name","model":"classic\|slim","skin":"<base64 PNG>","capeId"}` → `{"skinSha256"}`. PNG signature + IHDR 64x64 or 64x32, max 64 KB. `capeId` is `""` or one of `photon`, `zumrut`, `yakut`, `gece`, `obsidyen`. The first device to publish a name owns it (`409` for others); one name per device. |
| DELETE | `/skin` | device | unpublishes and releases the name |
| GET | `/skins?names=a,b` | none | `{"skins":[{"name","model","skinSha256","capeId","updated"}]}`; max 50 names, case-insensitive, unknown names are left out |
| GET | `/skin/{sha256}.png` | none | `image/png`, cached for a year (content-addressed) |

Status codes the launcher explains to the user: `404` not found, `409` device bound to another secret,
`410` invite expired or already used, `429` rate limited.

## Server requirements (security)

- Invite codes: store only `hash`; on redeem compute SHA-256 of the submitted code, compare, then delete it
  (single use) and create the friendship for both devices. Reject after `ttl`. Rate-limit redeem per device and per IP
  (62^18 ≈ 1.8·10^32 codes make guessing hopeless only with a rate limit in place).
- `/worlds` must return worlds only to confirmed friends of the owner. A world entry should expire if the owner
  does not refresh it (the launcher republishes when the share state changes; suggested expiry 6 hours).
- The launcher polls `/friend-requests`, `/friends` and `/worlds` every 30 seconds while it is open.
- PhotonChat requests find the target by the 5-digit codes its launcher registered. The hub cannot verify that a
  device really owns a PhotonChat code, so the target still has to accept every request. The invite code is the
  method that cannot be spoofed.
- Addresses are validated by the launcher before they reach the game's command line (`host:port` only).

## Running the reference server (`server/`)

```
cd server
npm test                     # unit tests (node:test)
PORT=8080 PPL_DATA=/var/lib/ppl-hub/hub.json PPL_TRUST_PROXY=1 node src/server.js
```

- Data is one JSON file (`PPL_DATA`), written atomically about 500 ms after a change. It must be on a persistent disk.
- HTTPS is provided by the host or a reverse proxy in front (Caddy, nginx). Set `PPL_TRUST_PROXY=1` only behind such a
  proxy, so rate limits use the real client IP.
- `GET /health` answers `{"ok":true}` for uptime checks.
- End-to-end test with the real launcher client: `tools/test_hub.sh` (builds `hub_e2e`, starts a local server).
