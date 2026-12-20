/* Live build: asks the bridge (bridge/worker.js) to start or reuse a cloud build, shows progress, then downloads.
   The bridge holds the GitHub token; this page never sees it. */
(function () {
  "use strict";
  var cfg = window.PPL_CONFIG || {};
  var bridge = (cfg.bridgeUrl || "").replace(/\/+$/, "");

  // Home page SHA card: fingerprints of the newest successful build, if the bridge is configured.
  var latest = document.getElementById("latest-sha");
  if (latest && bridge) {
    fetch(bridge + "/latest?platform=windows", { headers: { "Accept": "application/json" } })
      .then(function (r) { return r.ok ? r.json() : null; })
      .then(function (j) {
        if (!j || !j.sums || !Object.keys(j.sums).length) return;
        latest.innerHTML = "";
        Object.keys(j.sums).forEach(function (file) {
          var row = document.createElement("div");
          row.className = "sha-row";
          var name = document.createElement("span"); name.textContent = file;
          var code = document.createElement("code"); code.textContent = j.sums[file];
          var vt = document.createElement("a");
          vt.href = "https://www.virustotal.com/gui/file/" + encodeURIComponent(j.sums[file]);
          vt.target = "_blank"; vt.rel = "noopener"; vt.textContent = "VirusTotal";
          row.appendChild(name); row.appendChild(code); row.appendChild(vt);
          latest.appendChild(row);
        });
      })
      .catch(function () { /* keep the placeholder */ });
  }

  // Ready-made downloads: every button goes straight to the bridge's /get (newest finished build, no waiting).
  // Without a bridge the buttons keep their build-page links. Under each button: version and build date.
  var gets = document.querySelectorAll("a[data-get]");
  if (bridge && gets.length) {
    Array.prototype.forEach.call(gets, function (a) {
      var p = a.getAttribute("data-get");
      a.href = bridge + "/get?platform=" + encodeURIComponent(p);
      a.rel = "nofollow noopener";
      var info = a.querySelector("[data-get-info]");
      if (!info) return;
      fetch(bridge + "/latest?platform=" + encodeURIComponent(p), { headers: { "Accept": "application/json" } })
        .then(function (r) { return r.ok ? r.json() : null; })
        .then(function (j) {
          if (!j) return;
          var en, trt;
          if (j.id) {
            var d = j.built ? new Date(j.built) : null;
            var when = function (loc) {
              return d && !isNaN(d) ? d.toLocaleString(loc, { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" }) : "";
            };
            var v = j.version ? "v" + j.version : "";
            en = [v, when("en-GB")].filter(Boolean).join(" \u00b7 ") || "Ready";
            trt = [v, when("tr-TR")].filter(Boolean).join(" \u00b7 ") || "Hazır";
          } else {
            en = "First build starts when you press";
            trt = "Basınca ilk derleme başlar";
          }
          info.innerHTML = "";
          [["en", en], ["tr", trt]].forEach(function (x) {
            var s = document.createElement("span");
            s.setAttribute("lang", x[0]);
            s.textContent = x[1];
            info.appendChild(s);
          });
        })
        .catch(function () { /* keep the placeholder */ });
    });
  }

  var box = document.getElementById("live-build");
  if (!box) return;
  var startBtn = document.getElementById("build-start");
  var bar = document.getElementById("build-bar");
  var statusEl = document.getElementById("build-status");
  var stagesEl = document.getElementById("build-stages");
  var resultEl = document.getElementById("build-result");
  var shaList = document.getElementById("build-sha");
  var offline = document.getElementById("build-offline");
  var timer = null;
  var turnstileToken = "";
  var building = "windows"; // platform of the build being followed

  function q(id) { return encodeURIComponent(id) + "?platform=" + encodeURIComponent(building); }

  // build.html?platform=macos (linked from the launcher's update page) preselects that platform.
  var wanted = (location.search.match(/[?&]platform=([a-z]+)/) || [])[1];
  if (wanted) {
    var pick = document.querySelector('input[name="platform"][value="' + wanted + '"]');
    if (pick) pick.checked = true;
  }

  var TXT = {
    en: {
      queued: "Waiting for a free cloud runner...", running: "Building", done: "Build finished. Your download starts now.",
      reused: "A finished build of the same source is ready. No waiting.",
      joined: "Someone started this build a moment ago. Joining it.",
      busy: "The build service is busy right now. Try again in a few minutes.",
      limit: "Build limit reached for your network (2 per hour). Try again later.",
      failed: "The build failed. Nothing was downloaded. Details: ", net: "Could not reach the build service.",
      captcha: "Please complete the check above first.", again: "Download again", expired: "This build has expired. Start a new one.",
      elapsed: "elapsed",
      stages: { queued: "Queued", tools: "Toolchain", launcher: "Launcher + tests", engine: "Native engine", mod: "Mod (Gradle)", jar: "HybridEngine jar (arm64)", apk: "APK + checks", "package": "Packaging", ready: "Ready" }
    },
    tr: {
      queued: "Boş bir bulut makinesi bekleniyor...", running: "Derleniyor", done: "Derleme bitti. İndirme şimdi başlıyor.",
      reused: "Aynı kaynağın bitmiş bir derlemesi hazır. Beklemen gerekmiyor.",
      joined: "Bu derlemeyi az önce başka biri başlattı. Ona katılıyorsun.",
      busy: "Derleme hizmeti şu an yoğun. Birkaç dakika sonra tekrar dene.",
      limit: "Ağın için derleme sınırına ulaşıldı (saatte 2). Daha sonra tekrar dene.",
      failed: "Derleme başarısız oldu. Hiçbir şey indirilmedi. Ayrıntı: ", net: "Derleme hizmetine ulaşılamadı.",
      captcha: "Lütfen önce yukarıdaki doğrulamayı tamamla.", again: "Tekrar indir", expired: "Bu derlemenin süresi doldu (1 gün). Yeni bir derleme başlat.",
      elapsed: "geçen süre",
      stages: { queued: "Sırada", tools: "Araçlar", launcher: "Launcher + testler", engine: "Yerel motor", mod: "Mod (Gradle)", jar: "HybridEngine jar'ı (arm64)", apk: "APK + denetim", "package": "Paketleme", ready: "Hazır" }
    }
  };
  function t(k) { return (TXT[window.PPL_LANG ? window.PPL_LANG() : "en"] || TXT.en)[k]; }

  if (!bridge) {
    if (offline) offline.hidden = false;
    if (startBtn) { startBtn.disabled = true; startBtn.setAttribute("aria-disabled", "true"); }
    return;
  }
  box.hidden = false;
  if (offline) offline.hidden = true;

  // Optional Turnstile bot check.
  if (cfg.turnstileSiteKey) {
    window.pplTurnstile = function (token) { turnstileToken = token; };
    var holder = document.getElementById("turnstile");
    if (holder) {
      holder.innerHTML = '<div class="cf-turnstile" data-sitekey="' + cfg.turnstileSiteKey.replace(/[^A-Za-z0-9_-]/g, "") +
        '" data-callback="pplTurnstile" data-theme="dark"></div>';
      var s = document.createElement("script");
      s.src = "https://challenges.cloudflare.com/turnstile/v0/api.js";
      s.async = true; s.defer = true;
      document.head.appendChild(s);
    }
  }

  function platform() {
    var r = document.querySelector('input[name="platform"]:checked');
    return r ? r.value : "windows";
  }

  function setStatus(msg, err) {
    statusEl.textContent = msg;
    statusEl.classList.toggle("err", !!err);
  }

  function renderStages(list, current, finished) {
    stagesEl.innerHTML = "";
    (list || []).forEach(function (name, i) {
      var li = document.createElement("li");
      li.textContent = (t("stages") || {})[name] || name;
      if (finished || i < current) li.className = "done";
      else if (i === current) li.className = "now";
      stagesEl.appendChild(li);
    });
  }

  function fmtTime(sec) {
    sec = Math.max(0, Math.round(sec || 0));
    var m = Math.floor(sec / 60), s = sec % 60;
    return m + ":" + (s < 10 ? "0" : "") + s;
  }

  function renderSums(sums, run) {
    shaList.innerHTML = "";
    Object.keys(sums || {}).forEach(function (file, i) {
      var row = document.createElement("div");
      row.className = "sha-row";
      var name = document.createElement("span");
      name.textContent = file;
      var code = document.createElement("code");
      code.id = "bsha-" + i;
      code.textContent = sums[file];
      var vt = document.createElement("a");
      vt.href = "https://www.virustotal.com/gui/file/" + encodeURIComponent(sums[file]);
      vt.target = "_blank"; vt.rel = "noopener";
      vt.textContent = "VirusTotal";
      row.appendChild(name); row.appendChild(code); row.appendChild(vt);
      shaList.appendChild(row);
    });
    var commit = document.getElementById("build-commit");
    if (commit && run && run.commit) {
      commit.textContent = run.commit.slice(0, 12);
      var repo = /^[\w.-]+\/[\w.-]+$/.test(run.repo || "") ? run.repo : cfg.repo;
      commit.href = "https://github.com/" + repo + "/commit/" + run.commit;
    }
  }

  function download(id) {
    // A plain navigation: the bridge answers with a redirect to GitHub's short-lived signed URL.
    var a = document.createElement("a");
    a.href = bridge + "/download/" + q(id);
    a.rel = "noopener";
    document.body.appendChild(a);
    a.click();
    a.remove();
  }

  function poll(id) {
    clearTimeout(timer);
    fetch(bridge + "/build/" + q(id), { headers: { "Accept": "application/json" } })
      .then(function (r) { return r.json().then(function (j) { return { ok: r.ok, j: j }; }); })
      .then(function (res) {
        var j = res.j;
        if (!res.ok) throw new Error(j && j.error ? j.error : "HTTP");
        bar.style.width = Math.min(100, Math.max(3, j.percent || 0)) + "%";
        renderStages(j.stages, j.stage, j.status === "completed" && j.conclusion === "success");
        if (j.status !== "completed") {
          setStatus((j.status === "queued" ? t("queued") : t("running") + ": " + ((t("stages") || {})[j.stages[j.stage]] || "")) +
                    " (" + t("elapsed") + " " + fmtTime(j.elapsed) + ")");
          timer = setTimeout(function () { poll(id); }, 5000);
          return;
        }
        startBtn.disabled = false;
        if (j.conclusion !== "success") { setStatus(t("failed") + (j.conclusion || "?"), true); return; }
        if (j.expired) { setStatus(t("expired"), true); return; }
        setStatus(t("done"));
        renderSums(j.sums, j);
        resultEl.hidden = false;
        var again = document.getElementById("build-again");
        if (again) { again.href = bridge + "/download/" + q(id); }
        if (!box.dataset.downloaded) { box.dataset.downloaded = "1"; download(id); }
      })
      .catch(function () {
        setStatus(t("net"), true);
        timer = setTimeout(function () { poll(id); }, 10000);
      });
  }

  startBtn.addEventListener("click", startBuild);
  // build.html?platform=x&auto=1 (from a ready-download button when no finished build exists yet): start at once.
  if (wanted && /[?&]auto=1\b/.test(location.search) && !cfg.turnstileSiteKey) startBuild();

  function startBuild() {
    if (cfg.turnstileSiteKey && !turnstileToken) { setStatus(t("captcha"), true); return; }
    startBtn.disabled = true;
    resultEl.hidden = true;
    delete box.dataset.downloaded;
    building = platform();
    setStatus(t("queued"));
    bar.style.width = "3%";
    fetch(bridge + "/build", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ platform: building, turnstile: turnstileToken })
    })
      .then(function (r) { return r.json().then(function (j) { return { status: r.status, j: j }; }); })
      .then(function (res) {
        if (res.status === 429) { setStatus(t(res.j.reason === "busy" ? "busy" : "limit"), true); startBtn.disabled = false; return; }
        if (res.status !== 200 || !res.j.id) throw new Error(res.j && res.j.error);
        if (res.j.reused === "ready") setStatus(t("reused"));
        else if (res.j.reused === "running") setStatus(t("joined"));
        poll(res.j.id);
      })
      .catch(function () { setStatus(t("net"), true); startBtn.disabled = false; });
  }
})();
