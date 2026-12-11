// hub.js — PPL Hub HTTP API (/ppl/v1). Uç tanımları: docs/friend-hub-api.md.
// Kimlik: X-PPL-Device + Authorization: Bearer <64 hex>. İlk /register anahtarı cihaza bağlar (TOFU); sunucuda
// yalnızca anahtarın SHA-256'sı tutulur. Skin okuma uçları (GET /skins, GET /skin/<sha>.png) herkese açıktır.
'use strict';
const crypto = require('node:crypto');
const { RateLimiter } = require('./limits');

const MAX_BODY = 128 * 1024;
const MAX_SKIN = 64 * 1024;
const CAPES = new Set(['', 'photon', 'zumrut', 'yakut', 'gece', 'obsidyen']);
const DEVICE_RE = /^fip_[0-9a-f]{16}$/;
const SECRET_RE = /^[0-9a-f]{64}$/;
const HASH_RE = /^[0-9a-f]{64}$/;
const NAME_RE = /^[A-Za-z0-9_]{3,16}$/;
const INVITE_RE = /^[A-Za-z0-9]{18}$/;
const ADDR_RE = /^[A-Za-z0-9.-]{1,73}:[0-9]{1,5}$/;
const MC_RE = /^[0-9.]{1,16}$/;
const HOUR = 3600 * 1000;
const WORLD_TTL = 6 * HOUR;
const REQUEST_TTL = 30 * 24 * HOUR;
const MAX_INVITE_TTL = 7 * 24 * 3600;
const MAX_OPEN_INVITES = 20;     // cihaz başına
const MAX_OUT_REQUESTS = 50;     // cihaz başına bekleyen giden istek

const sha256 = (s) => crypto.createHash('sha256').update(s).digest('hex');
const pairKey = (a, b) => (a < b ? `${a}|${b}` : `${b}|${a}`);

class HttpError extends Error {
  constructor(status, msg) {
    super(msg);
    this.status = status;
  }
}
const fail = (status, msg) => {
  throw new HttpError(status, msg);
};

function str(v, max) {
  return typeof v === 'string' && v.length <= max ? v : '';
}

// PNG imzası + IHDR boyutu (64x64 ya da 64x32).
function validSkinPng(buf) {
  if (buf.length < 33 || buf.length > MAX_SKIN) return false;
  const sig = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  if (!buf.subarray(0, 8).equals(sig) || buf.toString('latin1', 12, 16) !== 'IHDR') return false;
  const w = buf.readUInt32BE(16), h = buf.readUInt32BE(20);
  return w === 64 && (h === 64 || h === 32);
}

function createHub({ store, now = () => Date.now(), trustProxy = false } = {}) {
  const d = store.data;
  const limits = {
    ip: new RateLimiter(300, 60 * 1000),          // genel: IP başına dakikada 300
    register: new RateLimiter(30, HOUR),          // IP başına saatte 30 kayıt
    redeem: new RateLimiter(10, 10 * 60 * 1000),  // cihaz/IP başına 10 dakikada 10 davet denemesi
    request: new RateLimiter(30, HOUR),           // cihaz başına saatte 30 arkadaşlık isteği
    skinPut: new RateLimiter(20, HOUR),           // cihaz başına saatte 20 skin yükleme
    skinGet: new RateLimiter(600, 60 * 1000),     // IP başına dakikada 600 skin okuma
  };

  function clientIp(req) {
    if (trustProxy) {
      const xf = req.headers['x-forwarded-for'];
      if (typeof xf === 'string' && xf) return xf.split(',')[0].trim();
    }
    return req.socket.remoteAddress || '?';
  }

  function auth(req) {
    const id = req.headers['x-ppl-device'];
    const m = /^Bearer ([0-9a-f]{64})$/.exec(req.headers.authorization || '');
    if (typeof id !== 'string' || !DEVICE_RE.test(id) || !m) fail(401, 'kimlik eksik');
    const dev = d.devices[id];
    if (!dev) fail(401, 'cihaz kayıtlı değil');
    const got = Buffer.from(sha256(m[1]), 'hex'), want = Buffer.from(dev.secretHash, 'hex');
    if (!crypto.timingSafeEqual(got, want)) fail(401, 'cihaz anahtarı yanlış');
    dev.seen = now();
    return id;
  }

  const friendsOf = (id) =>
    Object.values(d.friends)
      .filter((f) => f.a === id || f.b === id)
      .map((f) => ({ other: f.a === id ? f.b : f.a, via: f.via, created: f.created }));
  const areFriends = (a, b) => !!d.friends[pairKey(a, b)];
  const publicDevice = (id) => ({ id, name: d.devices[id]?.name || id });

  function befriend(a, b, via) {
    const k = pairKey(a, b);
    if (!d.friends[k]) d.friends[k] = { a, b, via, created: now() };
    for (const [rid, r] of Object.entries(d.requests))
      if ((r.from === a && r.to === b) || (r.from === b && r.to === a)) delete d.requests[rid];
  }

  function prune() {
    const t = now();
    for (const [h, v] of Object.entries(d.invites)) if (v.expires <= t) delete d.invites[h];
    for (const [o, w] of Object.entries(d.worlds)) if (w.expires <= t) delete d.worlds[o];
    for (const [r, v] of Object.entries(d.requests)) if (t - v.created > REQUEST_TTL) delete d.requests[r];
  }

  function releaseSkin(key) {
    const s = d.skins[key];
    if (!s) return;
    delete d.skins[key];
    if (!Object.values(d.skins).some((x) => x.skinSha256 === s.skinSha256)) delete d.blobs[s.skinSha256];
  }

  // ---- Uçlar ----
  const routes = [];
  const on = (method, re, fn) => routes.push({ method, re, fn });

  on('POST', /^\/register$/, (req, body) => {
    if (!limits.register.take(clientIp(req))) fail(429, 'çok fazla kayıt');
    const id = body.device, secret = body.secret;
    if (!DEVICE_RE.test(id || '') || !SECRET_RE.test(secret || '')) fail(400, 'geçersiz cihaz kimliği ya da anahtar');
    const h = sha256(secret);
    const dev = d.devices[id];
    if (dev && dev.secretHash !== h) fail(409, 'bu cihaz kimliği başka bir anahtarla kayıtlı');
    const name = NAME_RE.test(body.name || '') ? body.name : id;
    const pcCodes = Array.isArray(body.pcCodes) ? body.pcCodes.filter((c) => /^[0-9]{5}$/.test(c)).slice(0, 8) : [];
    d.devices[id] = { secretHash: h, name, pcCodes, created: dev?.created || now(), seen: now() };
    return {};
  });

  on('POST', /^\/friend-requests$/, (req, body, me) => {
    if (!limits.request.take(me)) fail(429, 'çok fazla istek');
    const code = str(body.to, 300).split('@')[0].trim();
    if (!/^[0-9]{5}$/.test(code)) fail(400, 'PhotonChat kodu 5 haneli olmalı');
    const targets = Object.entries(d.devices)
      .filter(([id, v]) => id !== me && (v.pcCodes || []).includes(code))
      .map(([id]) => id);
    if (!targets.length) fail(404, 'bu PhotonChat koduyla PPL kullanan biri bulunamadı');
    const out = Object.values(d.requests).filter((r) => r.from === me).length;
    if (out + targets.length > MAX_OUT_REQUESTS) fail(429, 'çok fazla bekleyen istek');
    for (const to of targets) {
      if (areFriends(me, to)) continue;
      if (Object.values(d.requests).some((r) => r.from === me && r.to === to)) continue;
      d.requests[crypto.randomBytes(9).toString('hex')] = { from: me, to, created: now() };
    }
    return {};
  });

  on('GET', /^\/friend-requests$/, (req, body, me) => ({
    requests: Object.entries(d.requests)
      .filter(([, r]) => r.to === me)
      .map(([id, r]) => ({ id, from: r.from, fromName: d.devices[r.from]?.name || r.from })),
  }));

  on('POST', /^\/friend-requests\/([0-9a-f]{18})\/(accept|decline)$/, (req, body, me, m) => {
    const r = d.requests[m[1]];
    if (!r || r.to !== me) fail(404, 'istek bulunamadı');
    delete d.requests[m[1]];
    if (m[2] === 'decline') return {};
    befriend(r.from, me, 'photonchat');
    return { friend: { ...publicDevice(r.from), via: 'photonchat' } };
  });

  on('POST', /^\/invites$/, (req, body, me) => {
    if (!HASH_RE.test(body.hash || '')) fail(400, 'geçersiz kod özeti');
    const ttl = Math.min(Math.max(Number(body.ttl) || 86400, 60), MAX_INVITE_TTL);
    if (Object.values(d.invites).filter((v) => v.owner === me).length >= MAX_OPEN_INVITES) fail(429, 'çok fazla açık davet kodu');
    if (d.invites[body.hash]) fail(409, 'bu kod zaten kayıtlı');
    d.invites[body.hash] = { owner: me, expires: now() + ttl * 1000 };
    return {};
  });

  on('POST', /^\/invites\/([0-9a-f]{64})\/revoke$/, (req, body, me, m) => {
    if (d.invites[m[1]]?.owner === me) delete d.invites[m[1]];
    return {};
  });

  on('POST', /^\/invites\/redeem$/, (req, body, me) => {
    if (!limits.redeem.take('d:' + me) || !limits.redeem.take('i:' + clientIp(req))) fail(429, 'çok fazla deneme, biraz sonra tekrar dene');
    if (!INVITE_RE.test(body.code || '')) fail(400, 'davet kodu 18 karakter olmalı');
    const h = sha256(body.code);
    const inv = d.invites[h];
    if (!inv || inv.expires <= now()) fail(410, 'kodun süresi dolmuş ya da kullanılmış');
    if (inv.owner === me) fail(400, 'kendi kodunu kullanamazsın');
    delete d.invites[h];  // tek kullanımlık
    befriend(inv.owner, me, 'invite');
    return { friend: { ...publicDevice(inv.owner), via: 'invite' } };
  });

  on('GET', /^\/friends$/, (req, body, me) => ({
    friends: friendsOf(me).map((f) => ({ ...publicDevice(f.other), via: f.via, addedAt: Math.floor(f.created / 1000) })),
  }));

  on('POST', /^\/friends\/(fip_[0-9a-f]{16})\/remove$/, (req, body, me, m) => {
    delete d.friends[pairKey(me, m[1])];
    return {};
  });

  on('POST', /^\/world$/, (req, body, me) => {
    if (!ADDR_RE.test(body.address || '')) fail(400, 'geçersiz adres');
    const port = Number(body.address.split(':')[1]);
    if (port < 1 || port > 65535) fail(400, 'geçersiz port');
    d.worlds[me] = {
      address: body.address,
      mc: MC_RE.test(body.mc || '') ? body.mc : '',
      motd: str(body.motd, 128),
      since: Math.floor(now() / 1000),
      expires: now() + WORLD_TTL,
    };
    return {};
  });

  on('POST', /^\/world\/clear$/, (req, body, me) => {
    delete d.worlds[me];
    return {};
  });

  on('GET', /^\/worlds$/, (req, body, me) => ({
    worlds: friendsOf(me)
      .filter((f) => d.worlds[f.other] && d.worlds[f.other].expires > now())
      .map((f) => {
        const w = d.worlds[f.other];
        return { owner: f.other, ownerName: d.devices[f.other]?.name || f.other, address: w.address, mc: w.mc, motd: w.motd, since: w.since };
      }),
  }));

  // ---- v3.5 PPL skinleri ----
  on('PUT', /^\/skin$/, (req, body, me) => {
    if (!limits.skinPut.take(me)) fail(429, 'çok fazla skin yükleme');
    if (!NAME_RE.test(body.name || '')) fail(400, 'geçersiz Minecraft adı');
    if (body.model !== 'classic' && body.model !== 'slim') fail(400, 'model classic ya da slim olmalı');
    const capeId = typeof body.capeId === 'string' ? body.capeId : '';
    if (!CAPES.has(capeId)) fail(400, 'bilinmeyen pelerin');
    if (typeof body.skin !== 'string' || body.skin.length > Math.ceil(MAX_SKIN / 3) * 4 + 4) fail(413, 'skin 64 KB sınırını aşıyor');
    const png = Buffer.from(body.skin, 'base64');
    if (!validSkinPng(png)) fail(400, 'skin 64x64 ya da 64x32 PNG olmalı');
    const key = body.name.toLowerCase();
    const cur = d.skins[key];
    if (cur && cur.device !== me) fail(409, 'bu ad başka bir PPL kullanıcısına ait');
    // Cihaz başka bir adla yayın yaptıysa eskisi bırakılır (cihaz başına tek ad).
    for (const [k, s] of Object.entries(d.skins)) if (s.device === me && k !== key) releaseSkin(k);
    const h = crypto.createHash('sha256').update(png).digest('hex');
    const old = cur?.skinSha256;
    d.blobs[h] = png.toString('base64');
    d.skins[key] = { device: me, name: body.name, model: body.model, skinSha256: h, capeId, updated: Math.floor(now() / 1000) };
    if (old && old !== h && !Object.values(d.skins).some((x) => x.skinSha256 === old)) delete d.blobs[old];
    return { skinSha256: h };
  });

  on('DELETE', /^\/skin$/, (req, body, me) => {
    for (const [k, s] of Object.entries(d.skins)) if (s.device === me) releaseSkin(k);
    return {};
  });

  const PUBLIC = [
    {
      method: 'GET',
      re: /^\/skins$/,
      fn: (req, url) => {
        const names = (url.searchParams.get('names') || '').split(',').filter(Boolean);
        if (names.length > 50) fail(400, 'en fazla 50 ad');
        const skins = [];
        for (const n of names) {
          if (!NAME_RE.test(n)) continue;
          const s = d.skins[n.toLowerCase()];
          if (s) skins.push({ name: s.name, model: s.model, skinSha256: s.skinSha256, capeId: s.capeId, updated: s.updated });
        }
        return { json: { skins } };
      },
    },
    {
      method: 'GET',
      re: /^\/skin\/([0-9a-f]{64})\.png$/,
      fn: (req, url, m) => {
        const b = d.blobs[m[1]];
        if (!b) fail(404, 'bulunamadı');
        return { png: Buffer.from(b, 'base64') };
      },
    },
  ];

  function send(res, status, obj, headers = {}) {
    const body = Buffer.isBuffer(obj) ? obj : Buffer.from(JSON.stringify(obj));
    res.writeHead(status, {
      'Content-Type': Buffer.isBuffer(obj) ? 'image/png' : 'application/json; charset=utf-8',
      'Content-Length': body.length,
      'X-Content-Type-Options': 'nosniff',
      ...headers,
    });
    res.end(body);
  }

  function readBody(req) {
    return new Promise((resolve, reject) => {
      const chunks = [];
      let size = 0;
      const declared = Number(req.headers['content-length'] || 0);
      if (declared > 8 * MAX_BODY) {  // çok büyük: okunmadan reddedilir, bağlantı kesilir
        reject(new HttpError(413, 'istek çok büyük'));
        return req.destroy();
      }
      req.on('data', (c) => {
        size += c.length;
        if (size <= MAX_BODY) chunks.push(c);  // sınırı aşan parçalar atılır, sonda 413
      });
      req.on('end', () =>
        size > MAX_BODY ? reject(new HttpError(413, 'istek çok büyük')) : resolve(Buffer.concat(chunks).toString('utf8')));
      req.on('error', reject);
    });
  }

  let lastSweep = 0;
  async function handle(req, res) {
    try {
      const url = new URL(req.url, 'http://hub');
      if (url.pathname === '/health') return send(res, 200, { ok: true });
      if (!url.pathname.startsWith('/ppl/v1/')) fail(404, 'bulunamadı');
      const p = url.pathname.slice(7);
      const ip = clientIp(req);
      if (now() - lastSweep > 60 * 1000) {
        lastSweep = now();
        prune();
        Object.values(limits).forEach((l) => l.sweep(now()));
      }
      for (const r of PUBLIC) {
        const m = r.method === req.method && r.re.exec(p);
        if (!m) continue;
        if (!limits.skinGet.take(ip)) fail(429, 'çok fazla istek');
        const out = r.fn(req, url, m);
        if (out.png) return send(res, 200, out.png, { 'Cache-Control': 'public, max-age=31536000, immutable' });
        return send(res, 200, out.json, { 'Cache-Control': 'public, max-age=60' });
      }
      if (!limits.ip.take(ip)) fail(429, 'çok fazla istek');
      const route = routes.find((r) => r.method === req.method && r.re.test(p));
      if (!route) fail(404, 'bulunamadı');
      const raw = req.method === 'GET' ? '' : await readBody(req);
      let body = {};
      if (raw) {
        try {
          body = JSON.parse(raw);
        } catch {
          fail(400, 'geçersiz JSON');
        }
        if (!body || typeof body !== 'object' || Array.isArray(body)) fail(400, 'gövde JSON nesnesi olmalı');
      }
      const me = p === '/register' ? null : auth(req);
      const out = route.fn(req, body, me, route.re.exec(p));
      if (req.method !== 'GET') store.dirty();
      return send(res, 200, out);
    } catch (e) {
      if (e instanceof HttpError) return send(res, e.status, { error: e.message }, e.status === 413 ? { Connection: 'close' } : {});
      console.error(e);
      return send(res, 500, { error: 'sunucu hatası' });
    }
  }

  return { handle, prune };
}

module.exports = { createHub, validSkinPng };
