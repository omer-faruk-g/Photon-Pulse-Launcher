/* Photon Pulse Launcher site: language switch, menu, copy buttons, ad slots, table of contents. No dependencies. */
(function () {
  "use strict";
  var cfg = window.PPL_CONFIG || {};
  var root = document.documentElement;
  var KEY = "ppl-lang";

  function readLang() {
    var q = new URLSearchParams(location.search).get("lang");
    if (q === "en" || q === "tr") return q;
    try { var s = localStorage.getItem(KEY); if (s === "en" || s === "tr") return s; } catch (e) { /* private mode */ }
    return "en";
  }

  function setLang(lang, save) {
    root.setAttribute("data-lang", lang);
    root.setAttribute("lang", lang);
    var t = root.getAttribute("data-title-" + lang);
    if (t) document.title = t;
    var d = root.getAttribute("data-desc-" + lang);
    var meta = document.querySelector('meta[name="description"]');
    if (d && meta) meta.setAttribute("content", d);
    document.querySelectorAll(".lang-toggle button").forEach(function (b) {
      b.setAttribute("aria-pressed", String(b.getAttribute("data-lang-set") === lang));
    });
    document.querySelectorAll("[data-ph-en]").forEach(function (el) {
      el.setAttribute("placeholder", el.getAttribute("data-ph-" + lang) || "");
    });
    if (save) { try { localStorage.setItem(KEY, lang); } catch (e) { /* ignore */ } }
    document.dispatchEvent(new CustomEvent("ppl:lang", { detail: lang }));
  }
  window.PPL_LANG = function () { return root.getAttribute("data-lang") || "en"; };

  setLang(readLang(), false);

  document.addEventListener("click", function (ev) {
    var b = ev.target.closest("[data-lang-set]");
    if (b) { setLang(b.getAttribute("data-lang-set"), true); return; }

    var m = ev.target.closest(".menu-btn");
    if (m) {
      var nav = document.getElementById("site-nav");
      var open = nav.classList.toggle("open");
      m.setAttribute("aria-expanded", String(open));
      return;
    }

    var c = ev.target.closest("[data-copy]");
    if (c) {
      var src = document.getElementById(c.getAttribute("data-copy"));
      var text = src ? src.textContent.trim() : "";
      if (!text || !navigator.clipboard) return;
      navigator.clipboard.writeText(text).then(function () {
        c.classList.add("done");
        setTimeout(function () { c.classList.remove("done"); }, 1400);
      });
    }
  });

  // Ads: hidden until enabled. ?ads=preview shows the empty frames for layout checks.
  var adsParam = new URLSearchParams(location.search).get("ads");
  if (cfg.ads || adsParam === "preview") root.classList.add("ads-on");
  if (adsParam === "preview") root.classList.add("ads-preview");
  // A slot without an ad unit inside stays hidden (Auto ads place their own ads), except in preview.
  if (adsParam !== "preview") document.querySelectorAll(".ad-slot").forEach(function (s) { if (!s.querySelector("ins")) s.classList.add("ad-empty"); });

  // Version labels and repository links come from config.js.
  document.querySelectorAll("[data-version]").forEach(function (el) { el.textContent = cfg.version || el.textContent; });

  // Table of contents: highlight the section in view.
  var links = Array.prototype.slice.call(document.querySelectorAll(".toc nav a[href^='#']"));
  if (links.length && "IntersectionObserver" in window) {
    var byId = {};
    links.forEach(function (a) { byId[a.getAttribute("href").slice(1)] = a; });
    var io = new IntersectionObserver(function (entries) {
      entries.forEach(function (e) {
        if (!e.isIntersecting) return;
        links.forEach(function (a) { a.classList.remove("active"); });
        var a = byId[e.target.id];
        if (a) a.classList.add("active");
      });
    }, { rootMargin: "-20% 0px -70% 0px" });
    Object.keys(byId).forEach(function (id) { var s = document.getElementById(id); if (s) io.observe(s); });
  }

  var y = document.getElementById("year");
  if (y) y.textContent = String(new Date().getFullYear());
})();
