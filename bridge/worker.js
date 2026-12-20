// PPL build bridge: a Cloudflare Worker between the website and GitHub Actions.
// It holds the GitHub token (never sent to the browser), starts .github/workflows/on-demand-build.yml, reports
// progress and redirects the browser to GitHub's short-lived signed download URL. See bridge/README.md.
// Windows, Linux and macOS build in REPO (this repository), Android builds in ANDROID_REPO (PPL-Android); both repositories
// carry a workflow file with the same name and the same run-name pattern.
//
// Routes:  POST /build {platform, turnstile}   GET /build/<runId>?platform=   GET /download/<runId>?platform=
//          GET /latest?platform=   GET /get?platform=  (instant download of the newest ready build)
//
// Ready-made builds: the Cloudflare cron below (wrangler.toml [triggers]) starts warm-builds.yml in both repositories
// every night at 00:00 Istanbul time, and warm-builds.yml also runs when a new version lands on main. Those builds
// keep their files for 3 days, so /get always has a finished build to hand out without waiting.
//
// Bindings (wrangler.toml / secrets): GH_TOKEN (secret), IP_SALT (secret), TURNSTILE_SECRET (secret, optional),
// RATE (KV namespace), REPO, ANDROID_REPO, WORKFLOW, ALLOWED_ORIGINS, MAX_CONCURRENT, PER_IP_HOUR,
// SITE_URL (where /get sends the browser when no build is ready), WARM_WORKFLOW (default warm-builds.yml).

const DESKTOP_STAGES = ["queued", "tools", "launcher", "engine", "mod", "package", "ready"];
const DESKTOP_PERCENT = [3, 12, 35, 55, 75, 92, 100];
const ANDROID_STAGES = ["queued", "tools", "jar", "apk", "package", "ready"];
const ANDROID_PERCENT = [3, 15, 40, 70, 92, 100];
const PLATFORMS = new Set(["windows", "linux", "macos", "android"]); // v7.0: macOS Universal (desktop repo)
const repoFor = (env, platform) => (platform === "android" ? env.ANDROID_REPO || "omer-faruk-g/PPL-Android" : env.REPO);
const MARGIN_MS = 15 * 60 * 1000; // never hand out a file that GitHub deletes within the next 15 minutes
const SITE_URL = "https://omer-faruk-g.github.io/Photon-Pulse-Launcher";

export default {
  // Cloudflare cron (wrangler.toml): the nightly 00:00 (Istanbul) rebuild in every repository.
  async scheduled(event, env, ctx) {
    ctx.waitUntil(nightly(env));
  },

  async fetch(req, env, ctx) {
    const origin = req.headers.get("Origin") || "";
    const allowed = (env.ALLOWED_ORIGINS || "").split(",").map((s) => s.trim()).filter(Boolean);
    const cors = {
      "Access-Control-Allow-Origin": allowed.includes(origin) ? origin : allowed[0] || "*",
      "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type",
      "Access-Control-Max-Age": "86400",
      "Vary": "Origin",
    };
    if (req.method === "OPTIONS") return new Response(null, { status: 204, headers: cors });

    const url = new URL(req.url);
    const json = (body, status = 200, extra = {}) =>
      new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", ...cors, ...extra } });

    try {
      if (req.method === "POST" && url.pathname === "/build") {
        if (allowed.length && !allowed.includes(origin)) return json({ error: "origin" }, 403);
        return await startBuild(req, env, json);
      }
      let m;
      const qp = url.searchParams.get("platform") || "windows";
      if (req.method === "GET" && (m = url.pathname.match(/^\/build\/(\d{1,20})$/))) {
        if (!PLATFORMS.has(qp)) return json({ error: "platform" }, 400);
        return await cached(req, ctx, () => buildStatus(env, qp, m[1], json));
      }
      if (req.method === "GET" && (m = url.pathname.match(/^\/download\/(\d{1,20})$/))) {
        if (!PLATFORMS.has(qp)) return json({ error: "platform" }, 400);
        return await download(env, qp, m[1], json);
      }
      if (req.method === "GET" && url.pathname === "/get") {
        if (!PLATFORMS.has(qp)) return json({ error: "platform" }, 400);
        return await getReady(req, env, ctx, qp);
      }
      if (req.method === "GET" && url.pathname === "/latest") {
        const platform = url.searchParams.get("platform") || "windows";
        if (!PLATFORMS.has(platform)) return json({ error: "platform" }, 400);
        return await cached(req, ctx, () => latest(env, platform, json));
      }
      return json({ error: "not found" }, 404);
    } catch (e) {
      return json({ error: "upstream", detail: String(e && e.message || e).slice(0, 200) }, 502);
    }
  },
};

// ---------- GitHub helpers ----------

function gh(env, repo, path, init = {}) {
  return fetch(`https://api.github.com/repos/${repo}${path}`, {
    ...init,
    headers: {
      "Authorization": `Bearer ${env.GH_TOKEN}`,
      "Accept": "application/vnd.github+json",
      "X-GitHub-Api-Version": "2022-11-28",
      "User-Agent": "ppl-build-bridge",
      ...(init.headers || {}),
    },
  });
}

async function ghJson(env, repo, path, init) {
  const r = await gh(env, repo, path, init);
  if (!r.ok) throw new Error(`GitHub ${r.status} on ${path.split("?")[0]}`);
  return r.json();
}

const titleFor = (platform) => `PPL ${platform} build`; // must match run-name in on-demand-build.yml
const workflowPath = (env) => `.github/workflows/${env.WORKFLOW}`;

async function getRun(env, repo, id) {
  const run = await ghJson(env, repo, `/actions/runs/${id}`);
  if (run.path !== workflowPath(env) && !String(run.path || "").startsWith(workflowPath(env) + "@")) {
    throw new Error("not an on-demand build");
  }
  return run;
}

async function runArtifact(env, repo, id) {
  const a = await ghJson(env, repo, `/actions/runs/${id}/artifacts?per_page=50`);
  return (a.artifacts || []).find((x) => x.name.startsWith("PPL-")) || null;
}

async function sums(env, repo, id) {
  const jobs = await ghJson(env, repo, `/actions/runs/${id}/jobs?per_page=50`);
  const pack = (jobs.jobs || []).find((j) => j.name === "Package");
  if (!pack) return {};
  const ann = await ghJson(env, repo, `/check-runs/${pack.id}/annotations?per_page=50`);
  const out = {};
  for (const a of ann) {
    if (a.title !== "SHA256") continue;
    const [file, sha] = String(a.message || "").trim().split(/\s+/);
    if (file && /^[0-9a-f]{64}$/.test(sha || "")) out[file] = sha;
  }
  return out;
}

// ---------- routes ----------

async function startBuild(req, env, json) {
  let body = {};
  try { body = await req.json(); } catch { /* empty */ }
  const platform = body.platform;
  if (!PLATFORMS.has(platform)) return json({ error: "platform" }, 400);
  const ip = req.headers.get("CF-Connecting-IP") || "0.0.0.0";

  if (env.TURNSTILE_SECRET) {
    const form = new FormData();
    form.append("secret", env.TURNSTILE_SECRET);
    form.append("response", String(body.turnstile || ""));
    form.append("remoteip", ip);
    const v = await (await fetch("https://challenges.cloudflare.com/turnstile/v0/siteverify", { method: "POST", body: form })).json();
    if (!v.success) return json({ error: "captcha" }, 403);
  }

  // Same source already built (or building) in the last 23 hours? Reuse it, no new run.
  const repo = repoFor(env, platform);
  const head = await ghJson(env, repo, `/commits/main`);
  const runsPath = `/actions/workflows/${env.WORKFLOW}/runs?branch=main&event=workflow_dispatch&per_page=50`;
  const runs = await ghJson(env, repo, runsPath);
  const since = Date.now() - 24 * 3600 * 1000;
  const mine = (runs.workflow_runs || []).filter((r) => r.display_title === titleFor(platform) && r.head_sha === head.sha);
  const running = mine.find((r) => r.status !== "completed" && Date.parse(r.created_at) > since);
  if (running) return json({ id: running.id, reused: "running" });
  for (const r of mine) {
    if (r.conclusion !== "success") continue;
    const art = await runArtifact(env, repo, r.id);
    if (usable(art)) return json({ id: r.id, reused: "ready" });
  }

  // Limits: per network per hour, and a global cap on parallel builds.
  const perHour = Number(env.PER_IP_HOUR || 2);
  const key = "ip:" + (await sha256Hex(`${ip}|${env.IP_SALT}|${new Date().toISOString().slice(0, 10)}`));
  const used = Number((await env.RATE.get(key)) || 0);
  if (used >= perHour) return json({ error: "limit", reason: "limit" }, 429);
  // The cap counts builds in both repositories.
  const other = [...new Set([env.REPO, repoFor(env, "android")])].filter((x) => x !== repo);
  let active = (runs.workflow_runs || []).filter((r) => r.status !== "completed").length;
  for (const o of other) {
    const or = await ghJson(env, o, runsPath);
    active += (or.workflow_runs || []).filter((r) => r.status !== "completed").length;
  }
  if (active >= Number(env.MAX_CONCURRENT || 3)) return json({ error: "busy", reason: "busy" }, 429);

  const r = await gh(env, repo, `/actions/workflows/${env.WORKFLOW}/dispatches`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ ref: "main", inputs: { platform }, return_run_details: true }),
  });
  if (!r.ok) return json({ error: "dispatch", status: r.status }, 502);
  const d = await r.json().catch(() => ({}));
  const id = d.workflow_run_id || d.id || Number(String(d.run_url || d.html_url || "").match(/runs\/(\d+)/)?.[1]);
  if (!id) return json({ error: "dispatch", detail: "no run id" }, 502);

  await env.RATE.put(key, String(used + 1), { expirationTtl: 3600 });
  return json({ id, reused: false });
}

async function buildStatus(env, platform, id, json) {
  const repo = repoFor(env, platform);
  const android = platform === "android";
  const STAGES = android ? ANDROID_STAGES : DESKTOP_STAGES;
  const PERCENT = android ? ANDROID_PERCENT : DESKTOP_PERCENT;
  const run = await getRun(env, repo, id);
  const started = Date.parse(run.run_started_at || run.created_at);
  const elapsed = Math.max(0, Math.round((Date.now() - started) / 1000));
  const base = { id: run.id, status: run.status, conclusion: run.conclusion, commit: run.head_sha, repo, stages: STAGES, elapsed };

  if (run.status === "completed") {
    if (run.conclusion !== "success") return json({ ...base, stage: 0, percent: 100 }, 200, { "Cache-Control": "max-age=60" });
    const art = await runArtifact(env, repo, id);
    return json({
      ...base, stage: STAGES.length - 1, percent: 100, expired: !art || art.expired,
      size: art ? art.size_in_bytes : 0, sums: await sums(env, repo, id),
    }, 200, { "Cache-Control": "max-age=60" });
  }

  const jobs = (await ghJson(env, repo, `/actions/runs/${id}/jobs?per_page=50`)).jobs || [];
  if (android) {
    const st = androidStage(jobs);
    return json({ ...base, stage: st, percent: PERCENT[st] }, 200, { "Cache-Control": "max-age=5" });
  }
  let stage = 0;
  const live = jobs.filter((j) => j.status === "in_progress");
  for (const j of live) {
    let s = 1;
    if (j.name === "Package") s = 5;
    else if (j.name.startsWith("HybridEngine mod")) s = 4;
    else {
      const step = (j.steps || []).find((x) => x.status === "in_progress");
      const n = step ? step.name : "";
      if (/HybridLauncher|pplg/i.test(n)) s = 2;
      else if (/engine|LuaJIT/i.test(n)) s = 3;
    }
    stage = Math.max(stage, s);
  }
  if (!live.length && jobs.some((j) => j.status === "completed")) {
    stage = jobs.some((j) => j.name.startsWith("HybridEngine mod") && j.status === "completed") ? 5 : 4;
  }
  return json({ ...base, stage, percent: PERCENT[stage] }, 200, { "Cache-Control": "max-age=5" });
}

// Android: one build job (toolchain -> HybridEngine jar -> APK), then Package.
function androidStage(jobs) {
  let stage = 0;
  for (const j of jobs.filter((x) => x.status === "in_progress")) {
    if (j.name === "Package") { stage = Math.max(stage, 4); continue; }
    const steps = j.steps || [];
    const now = steps.find((x) => x.status === "in_progress");
    const done = (re) => steps.some((x) => re.test(x.name) && x.status === "completed");
    let s = 1;
    if (now && /HybridEngine/i.test(now.name)) s = 2;
    else if (now && /APK/.test(now.name)) s = 3;
    else if (done(/HybridEngine/i)) s = done(/Build APK/) ? 3 : 2;
    stage = Math.max(stage, s);
  }
  if (!jobs.some((x) => x.status === "in_progress") && jobs.some((j) => j.name.startsWith("Android") && j.status === "completed")) stage = 4;
  return stage;
}

async function download(env, platform, id, json) {
  const repo = repoFor(env, platform);
  const run = await getRun(env, repo, id);
  if (run.status !== "completed" || run.conclusion !== "success") return json({ error: "not ready" }, 409);
  const art = await runArtifact(env, repo, id);
  if (!art || art.expired) return json({ error: "expired" }, 410);
  const loc = await signedUrl(env, repo, art.id);
  if (!loc) return json({ error: "download" }, 502);
  return new Response(null, { status: 302, headers: { "Location": loc, "Cache-Control": "no-store" } });
}

// GitHub's signed download URL of an artifact (valid about one minute, so it is fetched for every download).
async function signedUrl(env, repo, artifactId) {
  const r = await gh(env, repo, `/actions/artifacts/${artifactId}/zip`, { redirect: "manual" });
  const loc = r.headers.get("Location");
  return r.status === 302 && loc ? loc : null;
}

const usable = (art) => !!art && !art.expired && (!art.expires_at || Date.parse(art.expires_at) > Date.now() + MARGIN_MS);

// Newest successful build of main for this platform whose files are still there for a while.
async function readyBuild(env, platform) {
  const repo = repoFor(env, platform);
  const runs = await ghJson(env, repo, `/actions/workflows/${env.WORKFLOW}/runs?branch=main&status=success&per_page=30`);
  for (const r of runs.workflow_runs || []) {
    if (r.display_title !== titleFor(platform)) continue;
    const art = await runArtifact(env, repo, r.id);
    if (!usable(art)) continue;
    return { repo, run: r, art };
  }
  return null;
}

// GET /get?platform= : one click, no waiting. Redirects to the newest ready build's file; when nothing is ready
// (should only happen before the very first nightly build) it opens the build page, which starts a build at once.
async function getReady(req, env, ctx, platform) {
  const cache = caches.default;
  const key = new Request(`https://ppl-bridge.internal/ready/${platform}`);
  let pick = null;
  const hit = await cache.match(key);
  if (hit) pick = await hit.json();
  if (!pick) {
    const b = await readyBuild(env, platform);
    if (b) {
      pick = { repo: b.repo, art: b.art.id };
      ctx.waitUntil(cache.put(key, new Response(JSON.stringify(pick), { headers: { "Cache-Control": "max-age=120" } })));
    }
  }
  const loc = pick ? await signedUrl(env, pick.repo, pick.art) : null;
  if (loc) return new Response(null, { status: 302, headers: { "Location": loc, "Cache-Control": "no-store" } });
  if (pick) ctx.waitUntil(cache.delete(key));
  const site = (env.SITE_URL || SITE_URL).replace(/\/+$/, "");
  return new Response(null, {
    status: 302,
    headers: { "Location": `${site}/build.html?platform=${platform}&auto=1#live`, "Cache-Control": "no-store" },
  });
}

// Cron: start warm-builds.yml (nightly mode) in each repository. A repository without the file is skipped.
async function nightly(env) {
  const wf = env.WARM_WORKFLOW || "warm-builds.yml";
  const out = {};
  for (const repo of new Set([env.REPO, repoFor(env, "android")])) {
    const r = await gh(env, repo, `/actions/workflows/${wf}/dispatches`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ ref: "main", inputs: { nightly: true } }),
    }).catch((e) => ({ status: String(e) }));
    out[repo] = r.status;
    console.log(`nightly ${repo}: ${r.status}`);
  }
  return out;
}

async function latest(env, platform, json) {
  const b = await readyBuild(env, platform);
  if (!b) return json({ sums: {} }, 200, { "Cache-Control": "max-age=120" });
  const { repo, run: r, art } = b;
  const version = (art.name.match(/-(\d+(?:\.\d+)+)-[a-z]+$/) || [])[1] || "";
  return json({
    id: r.id, commit: r.head_sha, repo, version, built: r.updated_at || r.created_at, expires: art.expires_at,
    size: art.size_in_bytes, sums: await sums(env, repo, r.id),
  }, 200, { "Cache-Control": "max-age=120" });
}

// ---------- small utilities ----------

async function cached(req, ctx, produce) {
  const cache = caches.default;
  const key = new Request(req.url, { method: "GET" });
  const hit = await cache.match(key);
  if (hit) return hit;
  const res = await produce();
  if (res.status === 200 && res.headers.get("Cache-Control")) ctx.waitUntil(cache.put(key, res.clone()));
  return res;
}

async function sha256Hex(s) {
  const d = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s));
  return [...new Uint8Array(d)].map((b) => b.toString(16).padStart(2, "0")).join("");
}
