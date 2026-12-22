// End-to-end test of the relay on the real Workers runtime (wrangler dev, local, no Cloudflare account needed).
//   node test/relay.test.mjs                 starts `npx wrangler dev` itself
//   RELAY_URL=http://127.0.0.1:8787 node test/relay.test.mjs   uses a running instance
import { spawn, spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import assert from "node:assert/strict";
import { makeCode, normCode } from "../worker.js";

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let child = null;
const WIN = process.platform === "win32";
let base = process.env.RELAY_URL;

async function startDev() {
  const port = 18700 + Math.floor(Math.random() * 200);
  // Windows: npx is npx.cmd (needs a shell) and URL.pathname is "/C:/..." (not a valid cwd).
  child = spawn("npx", ["wrangler", "dev", "--port", String(port), "--ip", "127.0.0.1", "--var", "MAX_GUESTS:2"], {
    cwd: fileURLToPath(new URL("..", import.meta.url)),
    stdio: ["ignore", "pipe", "pipe"],
    detached: !WIN, // own process group: npx -> wrangler -> workerd all stop together
    shell: WIN,
  });
  let log = "";
  child.stdout.on("data", (d) => (log += d));
  child.stderr.on("data", (d) => (log += d));
  for (let i = 0; i < 120; i++) {
    if (/Ready on/.test(log)) return `http://127.0.0.1:${port}`;
    await sleep(500);
  }
  throw new Error("wrangler dev did not start:\n" + log);
}

function ws(path) {
  const w = new WebSocket(base.replace(/^http/, "ws") + path);
  w.binaryType = "arraybuffer";
  w.inbox = [];
  w.waiters = [];
  w.closed = new Promise((r) => w.addEventListener("close", (e) => r(e)));
  w.addEventListener("message", (e) => {
    const f = w.waiters.shift();
    if (f) f(e.data);
    else w.inbox.push(e.data);
  });
  w.next = (ms = 5000) =>
    w.inbox.length
      ? Promise.resolve(w.inbox.shift())
      : new Promise((res, rej) => {
          const t = setTimeout(() => rej(new Error("timeout waiting for message on " + path)), ms);
          w.waiters.push((d) => (clearTimeout(t), res(d)));
        });
  w.opened = new Promise((res, rej) => {
    w.addEventListener("open", () => res(true));
    w.addEventListener("error", () => res(false));
  });
  return w;
}

const tests = [];
const test = (name, fn) => tests.push([name, fn]);

test("code helpers", () => {
  const c = makeCode();
  assert.equal(c.length, 16);
  assert.equal(normCode("ppl-" + c.slice(0, 4) + "-" + c.slice(4, 8) + " " + c.slice(8)), c);
  assert.equal(normCode("ABCD"), "");
  assert.equal(normCode("0000000000000000"), ""); // 0 is not in the alphabet
});

test("plain HTTP routes", async () => {
  const r = await fetch(base + "/v1/health");
  assert.equal((await r.json()).proto, "pplrelay/1");
  assert.equal((await fetch(base + "/v1/host")).status, 426);
});

test("host, guest, accept, pipe both ways, close propagation", async () => {
  const ctl = ws("/v1/host");
  assert.ok(await ctl.opened);
  const hello = JSON.parse(await ctl.next());
  assert.equal(hello.t, "hello");
  assert.equal(normCode(hello.code), hello.code);

  assert.equal((await fetch(base + "/v1/room/" + hello.code)).status, 200);
  assert.equal((await fetch(base + "/v1/room/" + makeCode())).status, 404);
  const g = ws("/v1/join/PPL-" + hello.code.toLowerCase());
  assert.ok(await g.opened);
  const open = JSON.parse(await ctl.next());
  assert.equal(open.t, "open");

  const bad = ws(`/v1/accept/${hello.code}/${open.id}?k=wrong`);
  assert.equal(await bad.opened, false, "wrong key must be refused");

  const h = ws(`/v1/accept/${hello.code}/${open.id}?k=${hello.key}`);
  assert.ok(await h.opened);
  assert.deepEqual(JSON.parse(await g.next()), { t: "ready" });

  g.send(new Uint8Array([1, 2, 3]));
  assert.deepEqual([...new Uint8Array(await h.next())], [1, 2, 3]);
  const big = new Uint8Array(100000).map((_, i) => i & 255);
  h.send(big);
  assert.deepEqual(new Uint8Array(await g.next()), big);

  ctl.send("ping");
  assert.equal(await ctl.next(), "pong");

  g.close();
  await h.closed; // guest gone -> host data socket closed

  const g2 = ws("/v1/join/" + hello.code);
  assert.ok(await g2.opened);
  const open2 = JSON.parse(await ctl.next());
  assert.ok(open2.id > open.id);
  ctl.close();
  await g2.closed; // host gone -> room ends
  await sleep(200);
  const g3 = ws("/v1/join/" + hello.code);
  assert.equal(await g3.opened, false, "room must be gone after the host leaves");
});

test("wrong code and full room", async () => {
  assert.equal(await ws("/v1/join/" + makeCode()).opened, false);
  assert.equal(await ws("/v1/join/nope").opened, false);
  const ctl = ws("/v1/host");
  const hello = JSON.parse(await ctl.next());
  const a = ws("/v1/join/" + hello.code), b = ws("/v1/join/" + hello.code);
  assert.ok(await a.opened);
  assert.ok(await b.opened);
  assert.equal(await ws("/v1/join/" + hello.code).opened, false, "MAX_GUESTS=2");
  a.close();
  await sleep(300);
  assert.ok(await ws("/v1/join/" + hello.code).opened, "a slot frees up when a guest leaves");
  ctl.close();
});

try {
  if (!base) base = await startDev();
  let failed = 0;
  for (const [name, fn] of tests) {
    try {
      await fn();
      console.log("ok   " + name);
    } catch (e) {
      failed++;
      console.log("FAIL " + name + "\n     " + (e.stack || e));
    }
  }
  console.log(failed ? `${failed} failed` : `all ${tests.length} passed`);
  process.exitCode = failed ? 1 : 0;
} finally {
  if (child) {
    try {
      if (WIN) spawnSync("taskkill", ["/PID", String(child.pid), "/T", "/F"], { stdio: "ignore" });
      else process.kill(-child.pid, "SIGTERM");
    } catch {}
  }
  process.exit(process.exitCode);
}
