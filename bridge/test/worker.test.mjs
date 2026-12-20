// Offline test of bridge/worker.js with a fake GitHub API. Run: node bridge/test/worker.test.mjs
import assert from "node:assert/strict";
import worker from "../worker.js";

const REPO = "o/r", AREPO = "o/a", WF = "on-demand-build.yml";
const newState = (nextId) => ({ runs: [], artifacts: {}, jobs: {}, annotations: {}, dispatched: 0, nextId });
const states = { [REPO]: newState(100), [AREPO]: newState(5000) };
const state = states[REPO], astate = states[AREPO];
const kv = new Map();
const env = {
  GH_TOKEN: "t", IP_SALT: "s", REPO, ANDROID_REPO: AREPO, WORKFLOW: WF, ALLOWED_ORIGINS: "https://site.example",
  MAX_CONCURRENT: "3", PER_IP_HOUR: "2",
  RATE: { get: async (k) => kv.get(k) ?? null, put: async (k, v) => { kv.set(k, v); } },
};
globalThis.caches = { default: { match: async () => undefined, put: async () => {}, delete: async () => true } };
const ctx = { waitUntil() {} };

const reply = (body, status = 200, headers = {}) => new Response(body === null ? null : JSON.stringify(body), { status, headers });
globalThis.fetch = async (input, init = {}) => {
  const u = new URL(typeof input === "string" ? input : input.url);
  assert.equal(u.hostname, "api.github.com");
  const rm = u.pathname.match(/^\/repos\/(o\/[ar])(\/.*)$/);
  assert.ok(rm, "unknown repo in " + u.pathname);
  const state = states[rm[1]], p = rm[2], REPO = rm[1];
  if (p === "/commits/main") return reply({ sha: "abc" });
  if (p === `/actions/workflows/${WF}/runs`) {
    let runs = state.runs;
    if (u.searchParams.get("status") === "success") runs = runs.filter((r) => r.conclusion === "success");
    return reply({ workflow_runs: runs });
  }
  if (p === "/actions/workflows/warm-builds.yml/dispatches") {
    const b = JSON.parse(init.body);
    assert.deepEqual(b, { ref: "main", inputs: { nightly: true } });
    state.warm = (state.warm || 0) + 1;
    return new Response(null, { status: 204 });
  }
  if (p === `/actions/workflows/${WF}/dispatches`) {
    const b = JSON.parse(init.body);
    assert.equal(b.return_run_details, true);
    const id = state.nextId++;
    state.dispatched++;
    state.runs.unshift({ id, display_title: `PPL ${b.inputs.platform} build`, head_sha: "abc", status: "queued", conclusion: null,
      created_at: new Date().toISOString(), path: `.github/workflows/${WF}` });
    return reply({ workflow_run_id: id, run_url: `https://api.github.com/repos/${REPO}/actions/runs/${id}` });
  }
  let m;
  if ((m = p.match(/^\/actions\/runs\/(\d+)$/))) {
    const r = state.runs.find((x) => x.id === Number(m[1]));
    return r ? reply(r) : reply({}, 404);
  }
  if ((m = p.match(/^\/actions\/runs\/(\d+)\/artifacts$/))) return reply({ artifacts: state.artifacts[m[1]] || [] });
  if ((m = p.match(/^\/actions\/runs\/(\d+)\/jobs$/))) return reply({ jobs: state.jobs[m[1]] || [] });
  if ((m = p.match(/^\/check-runs\/(\d+)\/annotations$/))) return reply(state.annotations[m[1]] || []);
  if ((m = p.match(/^\/actions\/artifacts\/(\d+)\/zip$/))) {
    assert.equal(init.redirect, "manual");
    return new Response(null, { status: 302, headers: { Location: `https://blob.example/${m[1]}?sig=x` } });
  }
  throw new Error("unexpected " + p);
};

const call = (method, path, body, ip = "1.2.3.4") => worker.fetch(new Request("https://bridge.example" + path, {
  method, body: body ? JSON.stringify(body) : undefined,
  headers: { "Origin": "https://site.example", "CF-Connecting-IP": ip, "Content-Type": "application/json" },
}), env, ctx);

// 1. Start a build.
let r = await call("POST", "/build", { platform: "windows" });
assert.equal(r.status, 200);
let j = await r.json();
assert.equal(j.reused, false);
const id = j.id;

// 2. Second press while it runs joins the same build (no new dispatch).
r = await call("POST", "/build", { platform: "windows" }, "9.9.9.9");
j = await r.json();
assert.deepEqual([j.id, j.reused, state.dispatched], [id, "running", 1]);

// 3. Progress mapping.
const run = state.runs.find((x) => x.id === id);
run.status = "in_progress"; run.run_started_at = new Date(Date.now() - 90e3).toISOString();
state.jobs[id] = [{ id: 1, name: "Launcher, PPL Guard, engine.dll (Windows)", status: "in_progress", steps: [{ name: "HybridLauncher.exe (unit tests)", status: "in_progress" }] }];
j = await (await call("GET", `/build/${id}`)).json();
assert.equal(j.stages[j.stage], "launcher");
assert.ok(j.elapsed >= 89);

// 4. Finished: sums from annotations, download redirect.
run.status = "completed"; run.conclusion = "success";
state.jobs[id] = [{ id: 7, name: "Package", status: "completed", steps: [] }];
state.annotations[7] = [{ title: "SHA256", message: "HybridLauncher.exe " + "a".repeat(64) }, { title: "other", message: "x" }];
state.artifacts[id] = [{ id: 55, name: "PPL-6.4.0-windows", expired: false, size_in_bytes: 10 }];
j = await (await call("GET", `/build/${id}`)).json();
assert.equal(j.stage, 6);
assert.deepEqual(j.sums, { "HybridLauncher.exe": "a".repeat(64) });
r = await call("GET", `/download/${id}`);
assert.equal(r.status, 302);
assert.equal(r.headers.get("Location"), "https://blob.example/55?sig=x");

// 5. A finished build of the same commit is reused.
j = await (await call("POST", "/build", { platform: "windows" }, "5.5.5.5")).json();
assert.deepEqual([j.id, j.reused], [id, "ready"]);

// 6. Per-network limit (2 per hour) for new builds.
await call("POST", "/build", { platform: "linux" });            // 2nd new build from 1.2.3.4
state.runs.forEach((x) => { x.status = "completed"; x.conclusion = "failure"; });
r = await call("POST", "/build", { platform: "linux" });
assert.equal(r.status, 429);
assert.equal((await r.json()).reason, "limit");

// 7. Global concurrency cap.
state.runs.push(...[1, 2, 3].map((n) => ({ id: 900 + n, display_title: "PPL linux build", head_sha: "old", status: "in_progress", created_at: new Date().toISOString(), path: `.github/workflows/${WF}` })));
r = await call("POST", "/build", { platform: "linux" }, "7.7.7.7");
assert.equal(r.status, 429);
assert.equal((await r.json()).reason, "busy");

// 8. Input validation and foreign runs.
assert.equal((await call("POST", "/build", { platform: "mac" })).status, 400);
state.runs.push({ id: 777, path: ".github/workflows/other.yml", status: "completed", conclusion: "success" });
assert.equal((await call("GET", "/download/777")).status, 502);
assert.equal((await call("GET", "/build/abc")).status, 404);
r = await worker.fetch(new Request("https://bridge.example/build", { method: "POST", body: "{}", headers: { Origin: "https://evil.example" } }), env, ctx);
assert.equal(r.status, 403);

// 9. Android builds in its own repository, with its own stages, and still counts toward the global cap.
r = await call("POST", "/build", { platform: "android" }, "8.8.8.8");
assert.equal(r.status, 429);                                    // 3 desktop builds still running
state.runs.forEach((x) => { x.status = "completed"; x.conclusion = "failure"; });
j = await (await call("POST", "/build", { platform: "android" }, "8.8.8.8")).json();
assert.deepEqual([j.reused, astate.dispatched, state.dispatched], [false, 1, 2]);
const aid = j.id;
const arun = astate.runs.find((x) => x.id === aid);
assert.equal(arun.display_title, "PPL android build");
arun.status = "in_progress"; arun.run_started_at = new Date().toISOString();
astate.jobs[aid] = [{ id: 3, name: "Android APK (arm64)", status: "in_progress", steps: [
  { name: "HybridEngine jar (from the main PPL repository, arm64 engine inside)", status: "completed" },
  { name: "Toolchain - Rust (PetLib)", status: "in_progress" }] }];
j = await (await call("GET", `/build/${aid}?platform=android`)).json();
assert.deepEqual([j.stages[j.stage], j.repo], ["jar", AREPO]);
astate.jobs[aid][0].steps.push({ name: "Build APK", status: "in_progress" });
astate.jobs[aid][0].steps[1].status = "completed";
j = await (await call("GET", `/build/${aid}?platform=android`)).json();
assert.equal(j.stages[j.stage], "apk");
arun.status = "completed"; arun.conclusion = "success";
astate.jobs[aid] = [{ id: 4, name: "Android APK (arm64)", status: "completed" }, { id: 8, name: "Package", status: "completed" }];
astate.annotations[8] = [{ title: "SHA256", message: "PhotonPulseLauncher-6.2.0-arm64.apk " + "b".repeat(64) }];
astate.artifacts[aid] = [{ id: 66, name: "PPL-Android-6.2.0-android", expired: false, size_in_bytes: 10 }];
j = await (await call("GET", `/build/${aid}?platform=android`)).json();
assert.deepEqual([j.stages[j.stage], j.sums], ["ready", { "PhotonPulseLauncher-6.2.0-arm64.apk": "b".repeat(64) }]);
r = await call("GET", `/download/${aid}?platform=android`);
assert.equal(r.headers.get("Location"), "https://blob.example/66?sig=x");
assert.equal((await call("GET", `/download/${aid}`)).status, 502); // looked up in the desktop repository
assert.equal((await call("GET", `/build/${aid}?platform=ios`)).status, 400);
j = await (await call("GET", "/latest?platform=android")).json();
assert.equal(Object.keys(j.sums)[0], "PhotonPulseLauncher-6.2.0-arm64.apk");

// 10. v7.0 macOS builds in the desktop repository with the desktop stages; "mac" stays rejected.
astate.runs.forEach((x) => { x.status = "completed"; x.conclusion = "success"; });
j = await (await call("POST", "/build", { platform: "macos" }, "6.6.6.6")).json();
assert.equal(j.reused, false);
const mrun = state.runs.find((x) => x.id === j.id);
assert.equal(mrun.display_title, "PPL macos build");
mrun.status = "in_progress"; mrun.run_started_at = new Date().toISOString();
state.jobs[j.id] = [{ id: 11, name: "Launcher, PPL Guard (macOS Universal)", status: "in_progress", steps: [
  { name: "HybridLauncher.app (Universal, unit tests)", status: "in_progress" }] }];
let mj = await (await call("GET", `/build/${j.id}?platform=macos`)).json();
assert.deepEqual([mj.stages.length, mj.stages[mj.stage]], [7, "launcher"]);
mrun.status = "completed"; mrun.conclusion = "success";
state.jobs[j.id] = [{ id: 12, name: "Package", status: "completed" }];
state.annotations[12] = [{ title: "SHA256", message: "PhotonPulseLauncher-7.0.0-macos-universal.app.zip " + "c".repeat(64) }];
state.artifacts[j.id] = [{ id: 77, name: "PPL-7.0.0-macos", expired: false, size_in_bytes: 10 }];
mj = await (await call("GET", `/build/${j.id}?platform=macos`)).json();
assert.deepEqual([mj.stages[mj.stage], mj.sums], ["ready", { "PhotonPulseLauncher-7.0.0-macos-universal.app.zip": "c".repeat(64) }]);
assert.equal((await call("GET", `/download/${j.id}?platform=macos`)).headers.get("Location"), "https://blob.example/77?sig=x");
assert.equal((await call("POST", "/build", { platform: "mac" }, "6.6.6.7")).status, 400);

// 11. /get: one click, newest ready build, no waiting. Runs are listed newest first.
const site = "https://omer-faruk-g.github.io/Photon-Pulse-Launcher";
const soon = new Date(Date.now() + 5 * 60e3).toISOString(), later = new Date(Date.now() + 50 * 3600e3).toISOString();
const winRun = (rid, art) => ({ id: rid, display_title: "PPL windows build", head_sha: "abc", status: "completed", conclusion: "success",
  created_at: new Date().toISOString(), updated_at: "2026-12-20T21:14:00Z", path: `.github/workflows/${WF}`, _art: art });
state.runs = [winRun(301), winRun(300)];
state.artifacts[301] = [{ id: 91, name: "PPL-7.7.0-windows", expired: false, expires_at: soon, size_in_bytes: 5 }]; // about to vanish
state.artifacts[300] = [{ id: 90, name: "PPL-7.6.0-windows", expired: false, expires_at: later, size_in_bytes: 5 }];
r = await call("GET", "/get?platform=windows");
assert.deepEqual([r.status, r.headers.get("Location")], [302, "https://blob.example/90?sig=x"]);
state.artifacts[301][0].expires_at = later;                     // the newer build is now the one handed out
r = await call("GET", "/get");                                  // platform defaults to windows
assert.equal(r.headers.get("Location"), "https://blob.example/91?sig=x");
j = await (await call("GET", "/latest?platform=windows")).json();
assert.deepEqual([j.id, j.version, j.built, j.expires], [301, "7.7.0", "2026-12-20T21:14:00Z", later]);
state.runs = [];                                                // nothing ready: build page, which starts a build
r = await call("GET", "/get?platform=linux");
assert.deepEqual([r.status, r.headers.get("Location")], [302, `${site}/build.html?platform=linux&auto=1#live`]);
assert.equal((await call("GET", "/get?platform=ios")).status, 400);
astate.runs = [{ id: 401, display_title: "PPL android build", head_sha: "abc", status: "completed", conclusion: "success",
  created_at: new Date().toISOString(), path: `.github/workflows/${WF}` }];
astate.artifacts[401] = [{ id: 99, name: "PPL-Android-7.4.0-android", expired: false, expires_at: later, size_in_bytes: 5 }];
assert.equal((await call("GET", "/get?platform=android")).headers.get("Location"), "https://blob.example/99?sig=x");
// A ready build of the same commit is reused by POST /build even when it is older than 23 hours (3-day files).
state.runs = [winRun(302)];
state.runs[0].created_at = new Date(Date.now() - 40 * 3600e3).toISOString();
state.artifacts[302] = [{ id: 92, name: "PPL-7.7.0-windows", expired: false, expires_at: later, size_in_bytes: 5 }];
j = await (await call("POST", "/build", { platform: "windows" }, "4.4.4.4")).json();
assert.deepEqual([j.id, j.reused], [302, "ready"]);

// 12. Cloudflare cron: nightly warm builds in both repositories.
const waits = [];
await worker.scheduled({ cron: "0 21 * * *" }, env, { waitUntil: (p) => waits.push(p) });
await Promise.all(waits);
assert.deepEqual([state.warm, astate.warm], [1, 1]);

console.log("bridge worker: 12/12 OK");
