#!/usr/bin/env node
// Checks the static website before it is published (used by .github/workflows/pages.yml).
// Usage: node tools/site_check.mjs <site-dir>   (default: docs). No dependencies.
import fs from "node:fs";
import path from "node:path";

const dir = path.resolve(process.argv[2] || "docs");
const errors = [];
const fail = (msg) => errors.push(msg);

const walk = (d) => fs.readdirSync(d, { withFileTypes: true }).flatMap((e) => {
  const p = path.join(d, e.name);
  return e.isDirectory() ? walk(p) : [p];
});
const files = walk(dir);
const rel = (p) => path.relative(dir, p).split(path.sep).join("/");

// 1. No compiled or packaged binaries anywhere in the site.
const BIN = /\.(exe|jar|dll|so|dylib|msi|zip|7z|rar|class|bin|apk)$/i;
for (const f of files) if (BIN.test(f)) fail(`binary file in site: ${rel(f)}`);

const pages = files.filter((f) => f.endsWith(".html"));
if (pages.length < 6) fail(`expected at least 6 pages, found ${pages.length}`);

const textOf = (html) => html
  .replace(/<script[\s\S]*?<\/script>/gi, " ")
  .replace(/<style[\s\S]*?<\/style>/gi, " ")
  .replace(/<svg[\s\S]*?<\/svg>/gi, " ")
  .replace(/<[^>]+>/g, " ")
  .replace(/&[a-z#0-9]+;/gi, " ");
const words = (s) => (s.match(/[\p{L}\p{N}][\p{L}\p{N}'’.-]*/gu) || []).length;

// Returns the inner HTML of every element with lang="xx" (except <html>), matching nested tags of the same name.
function langBlocks(html, lang) {
  const out = [];
  const re = new RegExp(`<(\\w+)\\b[^>]*\\slang="${lang}"[^>]*>`, "g");
  let m;
  while ((m = re.exec(html))) {
    if (m[1] === "html") continue;
    const tag = m[1];
    const open = new RegExp(`<${tag}\\b`, "g");
    const close = new RegExp(`</${tag}>`, "g");
    let depth = 1, i = re.lastIndex;
    while (depth > 0) {
      open.lastIndex = i; close.lastIndex = i;
      const o = open.exec(html), c = close.exec(html);
      if (!c) { depth = -1; break; }
      if (o && o.index < c.index) { depth++; i = o.index + 1; } else { depth--; i = c.index + c[0].length; if (depth === 0) out.push(html.slice(re.lastIndex, c.index)); }
    }
  }
  return out;
}

// AdSense publisher: every page loads the script, ads.txt authorizes it, config.js switches the slots on.
const ADSENSE_PUB = "ca-pub-6679301670173007";
const ADSENSE_SRC = `pagead2.googlesyndication.com/pagead/js/adsbygoogle.js?client=${ADSENSE_PUB}`;
const ADS_TXT_LINE = "google.com, pub-6679301670173007, DIRECT, f08c47fec0942fa0";

const ids = new Map();
for (const f of pages) {
  const html = fs.readFileSync(f, "utf8");
  const name = rel(f);
  ids.set(name, new Set([...html.matchAll(/\sid="([^"]+)"/g)].map((m) => m[1])));

  const head = (html.match(/<head>([\s\S]*?)<\/head>/) || [])[1] || "";
  if (!head.includes("<!-- GOOGLE_ADSENSE_HEAD_SCRIPT -->")) fail(`${name}: AdSense head placeholder missing`);
  if (!head.includes(ADSENSE_SRC)) fail(`${name}: AdSense head script (${ADSENSE_PUB}) missing`);
  if (!/<title>[^<]{10,}<\/title>/.test(head)) fail(`${name}: <title> missing or too short`);
  if (!/<meta name="description" content="[^"]{20,}">/.test(head)) fail(`${name}: meta description missing`);
  if (!/<link rel="canonical" href="https:\/\/[^"]+">/.test(head)) fail(`${name}: canonical link missing`);
  if (!/data-title-tr="[^"]+"/.test(html)) fail(`${name}: Turkish title missing`);

  // Every translatable element has a partner in the other language.
  const en = (html.match(/\slang="en"/g) || []).length - 1; // minus <html lang="en">
  const tr = (html.match(/\slang="tr"/g) || []).length;
  if (en !== tr) fail(`${name}: ${en} English blocks but ${tr} Turkish blocks`);

  // No emoji: the site uses SVG icons.
  const emoji = textOf(html).match(/\p{Extended_Pictographic}/u);
  if (emoji) fail(`${name}: emoji found (${emoji[0]}); use an SVG icon`);

  if (name !== "404.html") {
    for (const slot of ["top", "bottom"]) if (!html.includes(`data-ad-slot="${slot}"`)) fail(`${name}: ad slot "${slot}" missing`);
  }
  if (html.includes('data-ad-slot="top"') && !html.includes("Advertisement / Reklam")) fail(`${name}: ad label missing`);

  // Internal links and anchors.
  for (const m of html.matchAll(/\s(?:href|src)="([^"]+)"/g)) {
    const url = m[1];
    if (/^(https?:|mailto:|data:)/.test(url) || url === "#") continue;
    const [file, hash] = url.split("#");
    const target = file ? path.join(path.dirname(f), file.split("?")[0]) : f;
    if (!fs.existsSync(target)) { fail(`${name}: broken link ${url}`); continue; }
    if (hash && target.endsWith(".html")) {
      const tHtml = fs.readFileSync(target, "utf8");
      if (!new RegExp(`\\sid="${hash}"`).test(tHtml)) fail(`${name}: missing anchor ${url}`);
    }
    if (url.includes("sprite.svg#")) {
      const sprite = fs.readFileSync(path.join(dir, "assets/icons/sprite.svg"), "utf8");
      if (!sprite.includes(`id="${hash}"`)) fail(`${name}: unknown icon ${hash}`);
    }
  }
}

// Guides: three guides, each at least 1,500 words in English and in Turkish.
const guidesPath = path.join(dir, "guides.html");
if (!fs.existsSync(guidesPath)) fail("guides.html missing");
else {
  const g = fs.readFileSync(guidesPath, "utf8");
  for (const id of ["vulkan", "guard", "fairplay"]) {
    const start = g.indexOf(`<section class="guide" id="${id}">`);
    if (start < 0) { fail(`guides.html: guide #${id} missing`); continue; }
    const end = g.indexOf("</section>", start);
    const sec = g.slice(start, end);
    for (const lang of ["en", "tr"]) {
      const n = langBlocks(sec, lang).map((b) => words(textOf(b))).reduce((a, b) => a + b, 0);
      console.log(`guide #${id} ${lang}: ${n} words`);
      if (n < 1500) fail(`guides.html: guide #${id} (${lang}) has ${n} words, needs 1500`);
    }
  }
  for (const slot of ["article", "side"]) if (!g.includes(`data-ad-slot="${slot}"`)) fail(`guides.html: ad slot "${slot}" missing`);
}

for (const f of ["robots.txt", "sitemap.xml", "assets/js/config.js", "assets/css/site.css", ".nojekyll"]) {
  if (!fs.existsSync(path.join(dir, f))) fail(`${f} missing`);
}

const adsTxt = path.join(dir, "ads.txt");
if (!fs.existsSync(adsTxt) || !fs.readFileSync(adsTxt, "utf8").includes(ADS_TXT_LINE)) fail("ads.txt: publisher line missing");
const cfgPath = path.join(dir, "assets/js/config.js");
if (fs.existsSync(cfgPath) && !/\bads:\s*true\b/.test(fs.readFileSync(cfgPath, "utf8"))) fail("assets/js/config.js: ads must be true");

if (errors.length) {
  console.error(`site_check: ${errors.length} problem(s)`);
  for (const e of errors) console.error("  - " + e);
  process.exit(1);
}
console.log(`site_check: OK (${pages.length} pages, ${files.length} files)`);
