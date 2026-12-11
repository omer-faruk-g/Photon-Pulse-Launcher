# PPL friend server API (v3.4) / Arkadaş sunucusu API'si

The launcher talks to a friend server ("hub") for friend requests, invite codes and LAN world notifications.
The server is **not** part of this repository. Set its address in the launcher (*Friends > Friend server*) or in
`launcher.json` as `"friendHub": "https://..."`. Only `https://` is accepted. When it is empty, the local friend
list, invite code generation and LAN sharing still work; only the parts that need two launchers to meet are off.

Launcher kaynağı: `launcher/src/friends.cpp` (`HttpHub`). Sunucu tarafı bu depoda değildir.

## Authentication

Every launcher has a device id (`fip_<16 hex>`, already used for PhotonChat device links) and a 64-hex device secret,
both stored in the encrypted `accounts.bin`. Every request carries:

```
X-PPL-Device: fip_0123456789abcdef
Authorization: Bearer <64 hex secret>
```

`POST /ppl/v1/register` `{"device","secret","name"}` is sent once per launcher session before the first call.
The server binds the secret to the device on first use (trust on first use) and answers `409` if the device is
already bound to a different secret. Servers should store only a hash of the secret.

## Endpoints (all under `/ppl/v1`, JSON bodies, `{"error": "..."}` on failure)

| Method | Path | Body | Response |
|---|---|---|---|
| POST | `/register` | `{"device","secret","name"}` | `200` |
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

Status codes the launcher explains to the user: `404` not found, `409` device bound to another secret,
`410` invite expired or already used, `429` rate limited.

## Server requirements (security)

- Invite codes: store only `hash`; on redeem compute SHA-256 of the submitted code, compare, then delete it
  (single use) and create the friendship for both devices. Reject after `ttl`. Rate-limit redeem per device and per IP
  (62^18 ≈ 1.8·10^32 codes make guessing hopeless only with a rate limit in place).
- `/worlds` must return worlds only to confirmed friends of the owner. A world entry should expire if the owner
  does not refresh it (the launcher republishes when the share state changes; suggested expiry 6 hours).
- The launcher polls `/friend-requests`, `/friends` and `/worlds` every 30 seconds while it is open.
- Addresses are validated by the launcher before they reach the game's command line (`host:port` only).
