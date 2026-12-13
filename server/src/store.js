// store.js — PPL Hub verisi: bellekte tutulur, JSON dosyasına atomik yazılır (geçici dosya + yeniden adlandırma).
// Küçük ölçek için (binlerce cihaz). Dosya yolu: PPL_DATA (varsayılan ./data/hub.json).
'use strict';
const fs = require('node:fs');
const path = require('node:path');

// v6.2: haritalar prototipsiz nesne: "__proto__", "constructor" gibi istemci anahtarları Object.prototype'a ulaşamaz.
const MAPS = ['devices', 'requests', 'friends', 'invites', 'worlds', 'skins', 'blobs'];
const dict = (src) => Object.assign(Object.create(null), src && typeof src === 'object' && !Array.isArray(src) ? src : {});

const EMPTY = () => ({
  v: 1,
  devices: {},      // id -> { secretHash, name, pcCodes: [], created, seen }
  requests: {},     // rid -> { from, to, created }
  friends: {},      // "a|b" (sıralı) -> { a, b, via, created }
  invites: {},      // sha256(kod) -> { owner, expires }
  worlds: {},       // sahip id -> { address, mc, motd, since, expires }
  skins: {},        // küçük harfli MC adı -> { device, name, model, skinSha256, capeId, updated }
  blobs: {},        // sha256 -> base64 PNG (yalnızca kullanılan skinler; kullanılmayan silinir)
});

class Store {
  constructor(file) {
    this.file = file;
    this.data = EMPTY();
    this.timer = null;
    if (file && fs.existsSync(file)) {
      const loaded = JSON.parse(fs.readFileSync(file, 'utf8'));
      this.data = Object.assign(EMPTY(), loaded);
    }
    for (const k of MAPS) this.data[k] = dict(this.data[k]);
  }
  // Değişiklikten sonra çağrılır; yazmalar 500 ms içinde birleştirilir.
  dirty() {
    if (!this.file || this.timer) return;
    this.timer = setTimeout(() => {
      this.timer = null;
      this.flush();
    }, 500);
    this.timer.unref?.();
  }
  flush() {
    if (!this.file) return;
    fs.mkdirSync(path.dirname(this.file), { recursive: true });
    const tmp = this.file + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(this.data));
    fs.renameSync(tmp, this.file);
  }
  close() {
    if (this.timer) {
      clearTimeout(this.timer);
      this.timer = null;
      this.flush();
    }
  }
}

module.exports = { Store };
