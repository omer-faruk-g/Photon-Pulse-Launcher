// PPL Röle (pplrelay/1): a Cloudflare Worker + Durable Object that lets a friend join a Minecraft LAN world over the
// internet without port forwarding, UPnP, a public IP or a rented server. Spec: docs/ppl-relay.md
//
// The relay is a dumb byte pipe between two WebSocket clients, both of them PPL launchers:
//   host  : opens the control socket   GET /v1/host            -> text {"t":"hello","code","key"}
//   guest : one socket per TCP conn.   GET /v1/join/<code>     -> host gets {"t":"open","id"} on control
//   host  : answers with a data socket GET /v1/accept/<code>/<id>?k=<key> -> guest gets {"t":"ready"}
//   GET /v1/room/<code> (plain HTTP) answers 200 while the host is sharing, 404 otherwise.
//   then every binary message on one side of a pair is forwarded unchanged to the other side.
// Minecraft's own protocol (and, with Microsoft accounts, its own encryption) runs inside the pipe untouched.
//
// One room = one Durable Object (named by the invite code), created next to the host, so the extra latency is one hop
// to the nearest Cloudflare location. The Hibernation API keeps an idle room (host waiting, nobody playing) at zero
// duration cost. Free plan: 100 000 requests/day; incoming WebSocket messages count 20:1, outgoing ones are free.
// Launchers coalesce TCP reads (about 10 ms) so a player costs roughly 30-60 incoming messages per second.

const CODE_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // 32 symbols, no 0/O/1/I
const CODE_LEN = 16; // 80 bits
const MAX_MSG = 256 * 1024;
const PROTO = "pplrelay/1";

export function makeCode(rand = (n) => crypto.getRandomValues(new Uint8Array(n))) {
  const b = rand(CODE_LEN);
  let s = "";
  for (let i = 0; i < CODE_LEN; i++) s += CODE_ALPHABET[b[i] & 31]; // 256 % 32 == 0: no modulo bias
  return s;
}

export function normCode(s) {
  if (typeof s !== "string") return "";
  const c = s.toUpperCase().replace(/^PPL[-\s]?/, "").replace(/[-\s]/g, "");
  if (c.length !== CODE_LEN) return "";
  for (const ch of c) if (!CODE_ALPHABET.includes(ch)) return "";
  return c;
}

function hex(bytes) {
  return [...bytes].map((x) => x.toString(16).padStart(2, "0")).join("");
}

function plain(status, text) {
  return new Response(text, { status, headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" } });
}

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    const p = url.pathname.split("/").filter(Boolean);
    if (req.method === "GET" && url.pathname === "/") return plain(200, "PPL relay " + PROTO + "\n");
    if (req.method === "GET" && url.pathname === "/v1/health")
      return new Response(JSON.stringify({ ok: true, proto: PROTO }), { headers: { "Content-Type": "application/json" } });
    if (p[0] !== "v1" || req.method !== "GET") return plain(404, "not found");
    if (p[1] === "room" && p.length === 3) {
      // Guests check a code before starting the game: 200 = a host is sharing, 404 = no such room.
      const c = normCode(p[2]);
      if (!c) return plain(400, "bad code");
      return env.ROOMS.get(env.ROOMS.idFromName(c)).fetch(
        new Request("https://room/" + c, { method: "GET", headers: { "x-ppl-role": "probe" } }));
    }
    if ((req.headers.get("Upgrade") || "").toLowerCase() !== "websocket") return plain(426, "websocket required");

    let code;
    const fwd = new Headers(req.headers);
    if (p[1] === "host" && p.length === 2) {
      code = makeCode();
      fwd.set("x-ppl-role", "host");
      fwd.set("x-ppl-code", code);
      fwd.set("x-ppl-key", hex(crypto.getRandomValues(new Uint8Array(16))));
    } else if (p[1] === "join" && p.length === 3) {
      code = normCode(p[2]);
      fwd.set("x-ppl-role", "guest");
    } else if (p[1] === "accept" && p.length === 4 && /^\d{1,9}$/.test(p[3])) {
      code = normCode(p[2]);
      fwd.set("x-ppl-role", "accept");
      fwd.set("x-ppl-id", p[3]);
      fwd.set("x-ppl-key", url.searchParams.get("k") || "");
    } else {
      return plain(404, "not found");
    }
    if (!code) return plain(400, "bad code");
    fwd.set("x-ppl-max-guests", String(env.MAX_GUESTS || 8));
    const stub = env.ROOMS.get(env.ROOMS.idFromName(code));
    return stub.fetch(new Request("https://room/" + code, { method: "GET", headers: fwd }));
  },
};

// Tags: "ctl" = host control socket, "g:<id>" = guest data socket, "h:<id>" = host data socket for that guest.
// Each socket also carries an attachment {tag, peer} so a woken (hibernated) object finds pairs without memory state.
export class Room {
  constructor(ctx, env) {
    this.ctx = ctx;
    this.env = env;
    // Keep-alive pings are answered by Cloudflare itself without waking the object.
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));
  }

  one(tag) {
    const a = this.ctx.getWebSockets(tag);
    return a.length ? a[0] : null;
  }

  accept(tag, peer) {
    const pair = new WebSocketPair();
    this.ctx.acceptWebSocket(pair[1], [tag]);
    pair[1].serializeAttachment({ tag, peer });
    return pair;
  }

  async fetch(req) {
    const h = req.headers;
    const role = h.get("x-ppl-role");
    const code = new URL(req.url).pathname.slice(1);
    const ctl = this.one("ctl");

    if (role === "host") {
      if (ctl) return plain(409, "room busy"); // 80-bit random code: practically never
      const key = h.get("x-ppl-key");
      await this.ctx.storage.put("key", key);
      await this.ctx.storage.put("next", 1);
      const pair = this.accept("ctl", null);
      pair[1].send(JSON.stringify({ t: "hello", proto: PROTO, code, key }));
      return new Response(null, { status: 101, webSocket: pair[0] });
    }

    if (!ctl) return plain(404, "no such room"); // host gone or wrong code
    if (role === "probe") return new Response(JSON.stringify({ ok: true }), { headers: { "Content-Type": "application/json" } });

    if (role === "guest") {
      const max = parseInt(h.get("x-ppl-max-guests") || "8", 10);
      if (this.ctx.getWebSockets().filter((w) => (w.deserializeAttachment() || {}).tag?.startsWith("g:")).length >= max)
        return plain(429, "room full");
      const id = (await this.ctx.storage.get("next")) || 1;
      await this.ctx.storage.put("next", id + 1);
      const pair = this.accept("g:" + id, "h:" + id);
      ctl.send(JSON.stringify({ t: "open", id }));
      // If the host never answers, the guest's launcher times out and closes; webSocketClose cleans up.
      return new Response(null, { status: 101, webSocket: pair[0] });
    }

    if (role === "accept") {
      const key = await this.ctx.storage.get("key");
      if (!key || h.get("x-ppl-key") !== key) return plain(403, "bad key");
      const id = h.get("x-ppl-id");
      const guest = this.one("g:" + id);
      if (!guest || this.one("h:" + id)) return plain(410, "guest gone");
      const pair = this.accept("h:" + id, "g:" + id);
      guest.send(JSON.stringify({ t: "ready" }));
      return new Response(null, { status: 101, webSocket: pair[0] });
    }
    return plain(400, "bad role");
  }

  async webSocketMessage(ws, msg) {
    const att = ws.deserializeAttachment() || {};
    if (!att.peer) return; // control socket: only "ping" (auto-answered) is expected
    if (typeof msg === "string") return; // data sockets carry binary only
    if (msg.byteLength > MAX_MSG) return ws.close(1009, "too big");
    const peer = this.one(att.peer);
    if (!peer) return ws.close(1011, "peer gone");
    try {
      peer.send(msg);
    } catch {
      ws.close(1011, "peer gone");
    }
  }

  async webSocketClose(ws, code, reason) {
    this.drop(ws);
  }

  async webSocketError(ws) {
    this.drop(ws);
  }

  drop(ws) {
    const att = ws.deserializeAttachment() || {};
    const close = (w, c, r) => {
      try {
        w.close(c, r);
      } catch {}
    };
    if (att.tag === "ctl") {
      // Host stopped sharing (or lost the connection): the whole room ends.
      for (const w of this.ctx.getWebSockets()) if (w !== ws) close(w, 1001, "host left");
      this.ctx.storage.deleteAll();
      return;
    }
    if (att.peer) {
      const peer = this.one(att.peer);
      if (peer) close(peer, 1000, "closed");
    }
  }
}
