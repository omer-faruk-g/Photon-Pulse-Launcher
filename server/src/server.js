// server.js — PPL Hub'ı başlatır. Ortam değişkenleri:
//   PORT (varsayılan 8080), PPL_DATA (varsayılan ./data/hub.json),
//   PPL_TRUST_PROXY=1 (HTTPS sonlandıran bir vekil/platform arkasındaysa istemci IP'si X-Forwarded-For'dan alınır).
// HTTPS'i barındırma platformu ya da önündeki vekil (Caddy, nginx) sağlar; launcher yalnızca https:// adresi kabul eder.
'use strict';
const http = require('node:http');
const path = require('node:path');
const { Store } = require('./store');
const { createHub } = require('./hub');

const port = Number(process.env.PORT) || 8080;
const store = new Store(process.env.PPL_DATA || path.join(__dirname, '..', 'data', 'hub.json'));
const hub = createHub({ store, trustProxy: process.env.PPL_TRUST_PROXY === '1' });
const server = http.createServer((req, res) => hub.handle(req, res));
server.headersTimeout = 15000;
server.requestTimeout = 20000;
server.listen(port, () => console.log(`PPL Hub dinliyor: ${port}`));

for (const sig of ['SIGINT', 'SIGTERM'])
  process.on(sig, () => {
    store.close();
    server.close(() => process.exit(0));
    setTimeout(() => process.exit(0), 2000).unref();
  });
