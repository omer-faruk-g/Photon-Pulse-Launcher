// PPL build bridge: a Cloudflare Worker between the website and GitHub Actions.
// It holds the GitHub token (never sent to the browser), starts .github/workflows/on-demand-build.yml, reports
// progress and redirects the browser to GitHub's short-lived signed download URL. See bridge/README.md.
//
// Routes:  POST /build {platform, turnstile}   GET /build/<runId>   GET /download/<runId>   GET /latest?platform=
//
// Bindings (wrangler.toml / secrets): GH_TOKEN (secret), IP_SALT (secret), TURNSTILE_SECRET (secret, optional),
// RATE (KV namespace), REPO, WORKFLOW, ALLOWED_ORIGINS, MAX_CONCURRENT, PER_IP_HOUR.

const STAGES = ["queued", "tools", "launcher", "engine", "mod", "package", "ready"];
const PERCENT = [3, 12, 35, 55, 75, 92, 100];
const PLATFORMS = new Set(["windows", "linux"]);
const REUSE_HOURS = 23; // artifacts live 24 h; leave a margin so a download never hits an expired file

export default {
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
      if (req.method === "GET" && (m = url.pathname.match(/^\/build\/(\d{1,20})$/))) {
        return await cached(req, ctx, () => buildStatus(env, m[1], json));
      }
      if (req.method === "GET" && (m = url.pathname.match(/^\/download\/(\d{1,20})$/))) {
        return await download(env, m[1], json);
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

function gh(env, path, init = {}) {
  return fetch(`https://api.github.com/repos/${env.REPO}${path}`, {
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

async function ghJson(env, path, init) {
  const r = await gh(env, path, init);
  if (!r.ok) throw new Error(`GitHub ${r.status} on ${path.split("?")[0]}`);
  return r.json();
}

const titleFor = (platform) => `PPL ${platform} build`; // must match run-name in on-demand-build.yml
const workflowPath = (env) => `.github/workflows/${env.WORKFLOW}`;

async function getRun(env, id) {
  const run = await ghJson(env, `/actions/runs/${id}`);
  if (run.path !== workflowPath(env) && !String(run.path || "").startsWith(workflowPath(env) + "@")) {
    throw new Error("not an on-demand build");
  }
  return run;
}

async function runArtifact(env, id) {
  const a = await ghJson(env, `/actions/runs/${id}/artifacts?per_page=50`);
  return (a.artifacts || []).find((x) => x.name.startsWith("PPL-")) || null;
}

async function sums(env, id) {
  const jobs = await ghJson(env, `/actions/runs/${id}/jobs?per_page=50`);
  const pack = (jobs.jobs || []).find((j) => j.name === "Package");
  if (!pack) return {};
  const ann = await ghJson(env, `/check-runs/${pack.id}/annotations?per_page=50`);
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
  const head = await ghJson(env, `/commits/main`);
  const runs = await ghJson(env, `/actions/workflows/${env.WORKFLOW}/runs?branch=main&event=workflow_dispatch&per_page=50`);
  const since = Date.now() - REUSE_HOURS * 3600 * 1000;
  const mine = (runs.workflow_runs || []).filter((r) =>
    r.display_title === titleFor(platform) && r.head_sha === head.sha && Date.parse(r.created_at) > since);
  const running = mine.find((r) => r.status !== "completed");
  if (running) return json({ id: running.id, reused: "running" });
  for (const r of mine) {
    if (r.conclusion !== "success") continue;
    const art = await runArtifact(env, r.id);
    if (art && !art.expired) return json({ id: r.id, reused: "ready" });
  }

  // Limits: per network per hour, and a global cap on parallel builds.
  const perHour = Number(env.PER_IP_HOUR || 2);
  const key = "ip:" + (await sha256Hex(`${ip}|${env.IP_SALT}|${new Date().toISOString().slice(0, 10)}`));
  const used = Number((await env.RATE.get(key)) || 0);
  if (used >= perHour) return json({ error: "limit", reason: "limit" }, 429);
  const active = (runs.workflow_runs || []).filter((r) => r.status !== "completed").length;
  if (active >= Number(env.MAX_CONCURRENT || 3)) return json({ error: "busy", reason: "busy" }, 429);

  const r = await gh(env, `/actions/workflows/${env.WORKFLOW}/dispatches`, {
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

async function buildStatus(env, id, json) {
  const run = await getRun(env, id);
  const started = Date.parse(run.run_started_at || run.created_at);
  const elapsed = Math.max(0, Math.round((Date.now() - started) / 1000));
  const base = { id: run.id, status: run.status, conclusion: run.conclusion, commit: run.head_sha, stages: STAGES, elapsed };

  if (run.status === "completed") {
    if (run.conclusion !== "success") return json({ ...base, stage: 0, percent: 100 }, 200, { "Cache-Control": "max-age=60" });
    const art = await runArtifact(env, id);
    return json({
      ...base, stage: 6, percent: 100, expired: !art || art.expired,
      size: art ? art.size_in_bytes : 0, sums: await sums(env, id),
    }, 200, { "Cache-Control": "max-age=60" });
  }

  const jobs = (await ghJson(env, `/actions/runs/${id}/jobs?per_page=50`)).jobs || [];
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

async function download(env, id, json) {
  const run = await getRun(env, id);
  if (run.status !== "completed" || run.conclusion !== "success") return json({ error: "not ready" }, 409);
  const art = await runArtifact(env, id);
  if (!art || art.expired) return json({ error: "expired" }, 410);
  const r = await gh(env, `/actions/artifacts/${art.id}/zip`, { redirect: "manual" });
  const loc = r.headers.get("Location");
  if (r.status !== 302 || !loc) return json({ error: "download", status: r.status }, 502);
  return new Response(null, { status: 302, headers: { "Location": loc, "Cache-Control": "no-store" } });
}

async function latest(env, platform, json) {
  const runs = await ghJson(env, `/actions/workflows/${env.WORKFLOW}/runs?branch=main&status=success&per_page=30`);
  for (const r of runs.workflow_runs || []) {
    if (r.display_title !== titleFor(platform)) continue;
    const art = await runArtifact(env, r.id);
    if (!art || art.expired) continue;
    return json({ id: r.id, commit: r.head_sha, sums: await sums(env, r.id) }, 200, { "Cache-Control": "max-age=300" });
  }
  return json({ sums: {} }, 200, { "Cache-Control": "max-age=300" });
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
