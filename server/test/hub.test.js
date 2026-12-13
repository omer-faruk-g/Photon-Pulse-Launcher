// hub.test.js — PPL Hub sunucu testleri (node --test). Gerçek HTTP sunucusu, geçici veri dosyası.
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const http = require('node:http');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const zlib = require('node:zlib');
const { Store } = require('../src/store');
const { createHub, validSkinPng } = require('../src/hub');

function png(w, h) {
  const crcTable = Array.from({ length: 256 }, (_, n) => {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    return c >>> 0;
  });
  const crc = (b) => {
    let c = 0xffffffff;
    for (const x of b) c = crcTable[(c ^ x) & 255] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  };
  const chunk = (type, data) => {
    const len = Buffer.alloc(4);
    len.writeUInt32BE(data.length);
    const td = Buffer.concat([Buffer.from(type), data]);
    const c = Buffer.alloc(4);
    c.writeUInt32BE(crc(td));
    return Buffer.concat([len, td, c]);
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0);
  ihdr.writeUInt32BE(h, 4);
  ihdr[8] = 8;
  ihdr[9] = 6;
  const raw = Buffer.alloc((w * 4 + 1) * h);
  return Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}

async function start(file, port = 0) {
  const store = new Store(file);
  const hub = createHub({ store });
  const server = http.createServer((q, r) => hub.handle(q, r));
  await new Promise((r) => server.listen(port, '127.0.0.1', r));
  const base = `http://127.0.0.1:${server.address().port}`;
  return { store, server, base };
}

function device(base, name, pcCodes = []) {
  const id = 'fip_' + crypto.randomBytes(8).toString('hex'), secret = crypto.randomBytes(32).toString('hex');
  const call = async (method, p, body, auth = true) => {
    const r = await fetch(base + '/ppl/v1' + p, {
      method,
      headers: Object.assign({ 'Content-Type': 'application/json' },
        auth ? { 'X-PPL-Device': id, Authorization: 'Bearer ' + secret } : {}),
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    const ct = r.headers.get('content-type') || '';
    return { status: r.status, headers: r.headers, body: ct.startsWith('image/') ? Buffer.from(await r.arrayBuffer()) : await r.json() };
  };
  return { id, secret, name, call, register: () => call('POST', '/register', { device: id, secret, name, pcCodes }) };
}

test('kimlik: kayitsiz, yanlis anahtar, ayni kimlik baska anahtar', async () => {
  const { server, base } = await start(null);
  const a = device(base, 'Ali');
  assert.equal((await a.call('GET', '/friends')).status, 401);
  assert.equal((await a.register()).status, 200);
  assert.equal((await a.call('GET', '/friends')).status, 200);
  const thief = device(base, 'X');
  thief.id = a.id;
  const r = await thief.call('POST', '/register', { device: a.id, secret: thief.secret, name: 'X' }, false);
  assert.equal(r.status, 409);
  assert.equal((await thief.call('GET', '/friends')).status, 401);
  assert.equal((await a.call('POST', '/register', { device: 'kotu', secret: 'x' })).status, 400);
  server.close();
});

test('davet kodu: sunucuda yalnizca ozet, tek kullanim, sure, hiz siniri', async () => {
  const { store, server, base } = await start(null);
  const a = device(base, 'Ali'), b = device(base, 'Ayse'), c = device(base, 'Can');
  await a.register(); await b.register(); await c.register();
  const code = 'Ab3xYzQ9kLmN7pRsTu', hash = crypto.createHash('sha256').update(code).digest('hex');
  assert.equal((await a.call('POST', '/invites', { hash, ttl: 3600 })).status, 200);
  assert.ok(!JSON.stringify(store.data).includes(code), 'kod duz metin saklanmaz');
  const r = await b.call('POST', '/invites/redeem', { code });
  assert.equal(r.status, 200);
  assert.equal(r.body.friend.name, 'Ali');
  assert.equal((await c.call('POST', '/invites/redeem', { code })).status, 410);
  // süre dolmuş kod
  const h2 = crypto.createHash('sha256').update('zzzzzzzzzzzzzzzzzz').digest('hex');
  await a.call('POST', '/invites', { hash: h2, ttl: 60 });
  store.data.invites[h2].expires = Date.now() - 1;
  assert.equal((await c.call('POST', '/invites/redeem', { code: 'zzzzzzzzzzzzzzzzzz' })).status, 410);
  // kaba kuvvet: 10 denemeden sonra 429
  let limited = false;
  for (let i = 0; i < 15; i++) {
    const t = await c.call('POST', '/invites/redeem', { code: crypto.randomBytes(9).toString('hex') });
    if (t.status === 429) limited = true;
  }
  assert.ok(limited, 'davet denemeleri sinirlanir');
  server.close();
});

test('dunyalar yalnizca arkadaslara, adres dogrulamasi', async () => {
  const { server, base } = await start(null);
  const a = device(base, 'Ali'), b = device(base, 'Ayse', ['54321']), c = device(base, 'Can');
  await a.register(); await b.register(); await c.register();
  await a.call('POST', '/friend-requests', { to: '54321@https://x' });
  const reqs = (await b.call('GET', '/friend-requests')).body.requests;
  assert.equal(reqs.length, 1);
  await b.call('POST', `/friend-requests/${reqs[0].id}/accept`, {});
  assert.equal((await a.call('POST', '/world', { address: '1.2.3.4:25565 --x', mc: '1.21.7' })).status, 400);
  assert.equal((await a.call('POST', '/world', { address: '85.1.2.3:25565', mc: '1.21.7', motd: 'D' })).status, 200);
  assert.equal((await b.call('GET', '/worlds')).body.worlds.length, 1);
  assert.equal((await c.call('GET', '/worlds')).body.worlds.length, 0);
  server.close();
});

test('skinler: dogrulama, ad sahipligi, herkese acik okuma, kalicilik', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'pplhub-'));
  const file = path.join(dir, 'hub.json');
  const { store, server, base } = await start(file);
  const a = device(base, 'Ali'), b = device(base, 'Ayse');
  await a.register(); await b.register();
  const skin = png(64, 64).toString('base64');
  assert.ok(validSkinPng(png(64, 32)) && !validSkinPng(png(32, 32)) && !validSkinPng(Buffer.from('GIF89a')));
  assert.equal((await a.call('PUT', '/skin', { name: 'Ali', model: 'slim', skin: png(128, 128).toString('base64'), capeId: '' })).status, 400);
  assert.equal((await a.call('PUT', '/skin', { name: 'Ali', model: 'slim', skin, capeId: 'korsan' })).status, 400);
  const put = await a.call('PUT', '/skin', { name: 'Ali', model: 'slim', skin, capeId: 'yakut' });
  assert.equal(put.status, 200);
  assert.equal((await b.call('PUT', '/skin', { name: 'ali', model: 'classic', skin, capeId: '' })).status, 409, 'ad baskasina ait');
  const big = await a.call('PUT', '/skin', { name: 'Ali', model: 'slim', skin: Buffer.alloc(200 * 1024).toString('base64'), capeId: '' });
  assert.ok(big.status === 413, 'buyuk govde reddedilir');
  const list = await a.call('GET', '/skins?names=ALI,Yok,bad name', undefined, false);
  assert.equal(list.status, 200);
  assert.deepEqual(list.body.skins.map((s) => [s.name, s.model, s.capeId]), [['Ali', 'slim', 'yakut']]);
  const img = await a.call('GET', `/skin/${put.body.skinSha256}.png`, undefined, false);
  assert.equal(img.status, 200);
  assert.equal(img.headers.get('content-type'), 'image/png');
  assert.equal(img.body.toString('base64'), skin);
  store.close();  // bekleyen yazmayı diske al
  const reloaded = new Store(file);  // yeniden başlatma: veri kalıcı
  assert.equal(reloaded.data.skins.ali.skinSha256, put.body.skinSha256);
  assert.ok(reloaded.data.devices[a.id] && !JSON.stringify(reloaded.data).includes(a.secret), 'anahtar duz metin saklanmaz');
  assert.equal((await a.call('DELETE', '/skin')).status, 200);
  assert.equal((await a.call('GET', '/skins?names=ali', undefined, false)).body.skins.length, 0);
  assert.equal((await a.call('GET', `/skin/${put.body.skinSha256}.png`, undefined, false)).status, 404, 'kullanilmayan skin silinir');
  assert.equal((await b.call('PUT', '/skin', { name: 'Ali', model: 'classic', skin, capeId: '' })).status, 200, 'birakilan ad alinabilir');
  store.close();
  server.close();
});

test('v6.2: prototip anahtarlari (__proto__, constructor) veri sizdirmaz ve kirletmez', async () => {
  const { Store: S } = require('../src/store');
  const st = new S(null);
  for (const k of ['devices', 'skins', 'blobs', 'invites']) assert.strictEqual(Object.getPrototypeOf(st.data[k]), null);
  const hub = createHub({ store: st });
  const srv = http.createServer(hub.handle);
  await new Promise((r) => srv.listen(0, '127.0.0.1', r));
  const port = srv.address().port;
  try {
    const body = await new Promise((resolve, reject) => {
      http.get({ host: '127.0.0.1', port, path: '/ppl/v1/skins?names=constructor,__proto__,toString,hasOwnProperty' }, (res) => {
        let b = '';
        res.on('data', (c) => (b += c));
        res.on('end', () => resolve(JSON.parse(b)));
      }).on('error', reject);
    });
    assert.deepStrictEqual(body.skins, []);
    assert.strictEqual({}.polluted, undefined);
  } finally {
    srv.close();
  }
});
