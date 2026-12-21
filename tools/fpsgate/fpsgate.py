#!/usr/bin/env python3
"""PPL FPS kapısı: aynı makinede eski (base) ve yeni (head) HybridEngine'i aynı sahnede ölçer, karşılaştırır.

Alt komutlar (yalnız Python standart kitaplığı; Windows, Linux, macOS):
  fetch-mods  Fabric API ve Sodium'u Modrinth'ten indirir, Modrinth'in verdiği SHA-512 ile doğrular.
  run         base/head jar'larını sırayı her turda çevirerek (ABBA) portablemc ile koşar; <out>/<ad>/rN.json toplar.
  compare     base ve head JSON'larını karşılaştırır, Markdown + JSON rapor yazar; FPS düşüşü toleransı aşarsa çıkış 1.

Kural: kapı ortalama FPS'e (tüm yol, turların medyanı) bakar. Eşit ya da yüksek FPS geçer ve kazanç raporda yazılır.
Bölüm ve %1 düşük değerleri raporda gösterilir; bölümde toleransı aşan düşüş uyarıdır, kapıyı kapatmaz (kısa bölümler
paylaşımlı CI makinesinde gürültülüdür). Ölçüm alınamazsa (head çöktü, zaman aşımı) kapı kapanır.
"""
import argparse
import hashlib
import json
import os
import shutil
import statistics
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

MC = "1.21.7"
LOADER = "0.19.3"
UA = "PhotonPulseLauncher-FpsGate"
# Modrinth proje kimlikleri ve sabit dosya adları (HybridEngine 1.21.7 profili ile aynı).
MODS = [
    ("P7dR8mSH", "1.21.7", "fabric-api-0.128.1+1.21.7.jar"),
    ("AANobbMI", "1.21.8", "sodium-fabric-0.7.3+mc1.21.8.jar"),
]
# İlk açılışta başlık ekranı yerine çıkan erişilebilirlik ekranını ve sesleri kapatır; bench ayarları kendisi zorlar.
OPTIONS_TXT = "onboardAccessibility:false\npauseOnLostFocus:false\ntutorialStep:none\nskipMultiplayerWarning:true\nsoundCategory_master:0.0\n"


def log(msg):
    print(msg, flush=True)


# ---------------------------------------------------------------- fetch-mods
def _get(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def fetch_mods(dest: Path):
    dest.mkdir(parents=True, exist_ok=True)
    for project, game, filename in MODS:
        target = dest / filename
        meta = json.loads(_get(f"https://api.modrinth.com/v2/project/{project}/version?loaders=%5B%22fabric%22%5D"
                               f"&game_versions=%5B%22{game}%22%5D"))
        f = next((f for v in meta for f in v["files"] if f["filename"] == filename), None)
        if f is None:
            sys.exit(f"Modrinth'te bulunamadı: {filename}")
        want = f["hashes"]["sha512"]
        if target.is_file() and hashlib.sha512(target.read_bytes()).hexdigest() == want:
            log(f"hazır: {filename}")
            continue
        data = _get(f["url"])
        got = hashlib.sha512(data).hexdigest()
        if got != want:
            sys.exit(f"SHA-512 uyuşmuyor: {filename}")
        target.write_bytes(data)
        log(f"indirildi + SHA-512 doğrulandı: {filename}")


# ---------------------------------------------------------------- run
def _prepare_instance(inst: Path, mods: list, bench: Path, engine: Path):
    (inst / "mods").mkdir(parents=True, exist_ok=True)
    for old in (inst / "mods").glob("*.jar"):
        old.unlink()
    for m in mods + [bench, engine]:
        shutil.copy2(m, inst / "mods" / m.name)
    opts = inst / "options.txt"
    if not opts.exists():
        opts.write_text(OPTIONS_TXT, encoding="utf-8")
    latest = inst / "pplbench" / "latest.json"
    if latest.exists():
        latest.unlink()


def _launch(pmc, main_dir: Path, inst: Path, label: str, resolution: str, jvm: str, jvm_args: list, timeout: int, logf: Path):
    cmd = [pmc, "--main-dir", str(main_dir), "start", f"fabric:{MC}:{LOADER}", "--mc-dir", str(inst),
           "--resolution", resolution, "-u", "PplBench"]
    if jvm:
        cmd += ["--jvm", jvm]
    for a in ["-Xmx3G", "-Dpplbench.auto=true", f"-Dpplbench.label={label}", "-Dhybridengine.launcher=fpsgate"] + jvm_args:
        cmd.append("--jvm-arg=" + a)  # "=" biçimi: "-X..." değeri seçenek sanılmasın
    log("$ " + " ".join(cmd))
    t0 = time.time()
    with open(logf, "w", encoding="utf-8", errors="replace") as out:
        try:
            p = subprocess.run(cmd, stdout=out, stderr=subprocess.STDOUT, timeout=timeout)
            code = p.returncode
        except subprocess.TimeoutExpired:
            code = "zaman aşımı"
    return code, time.time() - t0


def run(args):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    main_dir = Path(args.main_dir)
    mods = [Path(p) for p in args.mod]
    bench = Path(args.bench)
    variants = []
    for v in args.variant:
        name, _, jar = v.partition("=")
        variants.append((name, Path(jar)))
    for _, jar in variants + [("bench", bench)]:
        if not jar.is_file():
            sys.exit(f"jar yok: {jar}")
    if args.download_only:
        # Oyun dosyalarını indirmek için bir kez kuru açılış (ölçüme sayılmaz): portablemc --dry kurulumu yapar.
        subprocess.run([args.portablemc, "--main-dir", str(main_dir), "start", f"fabric:{MC}:{LOADER}", "--dry"], check=True)
        return 0
    failures = 0
    for r in range(args.rounds):
        order = variants if r % 2 == 0 else list(reversed(variants))  # ABBA: makinedeki ısınma/kayma iki tarafa eşit
        for name, jar in order:
            inst = main_dir / "instances" / name
            _prepare_instance(inst, mods, bench, jar)
            (out / name).mkdir(exist_ok=True)
            logf = out / name / f"r{r + 1}.log"
            code, secs = _launch(args.portablemc, main_dir, inst, name, args.resolution, args.jvm, args.jvm_arg,
                                 args.timeout, logf)
            src = inst / "pplbench" / "latest.json"
            if src.is_file():
                shutil.copy2(src, out / name / f"r{r + 1}.json")
                d = json.loads(src.read_text(encoding="utf-8"))
                log(f"[tur {r + 1}] {name}: ort {d['total']['avgFps']:.1f} FPS, %1 düşük {d['total']['low1Fps']:.1f}"
                    f" ({secs:.0f} s, çıkış {code})" + (f" HATA: {d['error']}" if d.get("error") else ""))
            else:
                failures += 1
                log(f"[tur {r + 1}] {name}: SONUÇ YOK (çıkış {code}, {secs:.0f} s). Son satırlar:")
                lines = logf.read_text(encoding="utf-8", errors="replace").splitlines()
                for line in lines[-25:]:
                    log("    " + line)
    return 0 if failures == 0 else 2


# ---------------------------------------------------------------- compare
def _load(paths):
    runs = []
    for p in paths:
        p = Path(p)
        if not p.exists():
            continue
        files = sorted(p.glob("*.json")) if p.is_dir() else [p]
        for f in files:
            d = json.loads(f.read_text(encoding="utf-8"))
            if d.get("schema") == "pplbench/1":
                runs.append(d)
    return runs


def _summary(runs):
    ok = [r for r in runs if not r.get("error") and r["total"]["frames"] > 0]
    if not ok:
        return None
    seg_names = [s["name"] for s in ok[0]["segments"]]

    def med(vals):
        return statistics.median(vals)

    def spread(vals):
        m = med(vals)
        return 100.0 * (max(vals) - min(vals)) / m if m and len(vals) > 1 else 0.0

    tot = [r["total"]["avgFps"] for r in ok]
    return {
        "runs": len(ok),
        "failed": len(runs) - len(ok),
        "avgFps": med(tot),
        "low1Fps": med([r["total"]["low1Fps"] for r in ok]),
        "p99Ms": med([r["total"]["p99Ms"] for r in ok]),
        "spreadPct": spread(tot),
        "segments": {n: {"avgFps": med([r["segments"][i]["avgFps"] for r in ok]),
                         "low1Fps": med([r["segments"][i]["low1Fps"] for r in ok])} for i, n in enumerate(seg_names)},
        "env": {k: ok[0].get(k, "") for k in ("hybridengine", "mc", "glRenderer", "os", "cpuThreads", "window")},
        "settings": ok[0].get("settings", {}),
    }


def _pct(new, old):
    return 100.0 * (new - old) / old if old else 0.0


def compare(args):
    base = _summary(_load(args.base))
    head = _summary(_load(args.head))
    tol = args.tolerance
    lines = []
    verdict, reason = "GECTI", ""
    if head is None:
        verdict, reason = "KALDI", "Yeni sürümde ölçüm alınamadı (oyun açılmadı, çöktü ya da zaman aşımı)."
    elif base is None:
        verdict, reason = "GECTI", "Önceki sürümde ölçüm alınamadı; kıyas yok, yalnızca yeni sürümün değerleri yazıldı."
    else:
        d = _pct(head["avgFps"], base["avgFps"])
        if d < -tol:
            verdict = "KALDI"
            reason = f"Ortalama FPS %{-d:.2f} düştü (tolerans %{tol:g})."
        elif d >= 0:
            reason = f"Ortalama FPS %{d:.2f} arttı."
        else:
            reason = f"Ortalama FPS %{-d:.2f} düştü, tolerans (%{tol:g}) içinde."
    icon = "✅" if verdict == "GECTI" else "❌"
    lines.append(f"## {icon} FPS kapısı: {'GEÇTİ' if verdict == 'GECTI' else 'KALDI'}")
    lines.append("")
    lines.append(reason)
    lines.append("")
    if args.note:
        lines.append(args.note)
        lines.append("")
    if head is not None:
        env = head["env"]
        lines.append(f"Makine: {env['glRenderer']} | {env['os']} | {env['cpuThreads']} iş parçacığı | pencere {env['window']}"
                     f" | MC {env['mc']} | görüş {head['settings'].get('renderDistance', '?')}")
        lines.append("")
        lines.append("| | Önceki (" + (base["env"]["hybridengine"] if base else "-") + ") | Yeni (" + env["hybridengine"]
                     + ") | Fark |")
        lines.append("|---|---:|---:|---:|")

        def row(label, b, h, higher_better=True):
            if b is None:
                return f"| {label} | - | {h:.1f} | - |"
            p = _pct(h, b) if higher_better else -_pct(h, b)
            mark = " ⚠️" if p < -tol else ""
            return f"| {label} | {b:.1f} | {h:.1f} | {'+' if p >= 0 else ''}{p:.2f}%{mark} |"

        lines.append(row("**Ortalama FPS (kapı)**", base and base["avgFps"], head["avgFps"]))
        lines.append(row("%1 düşük FPS", base and base["low1Fps"], head["low1Fps"]))
        lines.append(row("Kare süresi p99 (ms, düşük iyi)", base and base["p99Ms"], head["p99Ms"], higher_better=False))
        for n, s in head["segments"].items():
            bs = base["segments"].get(n) if base else None
            lines.append(row(f"{n}: ort FPS", bs and bs["avgFps"], s["avgFps"]))
        lines.append("")
        lines.append(f"Tur sayısı: önceki {base['runs'] if base else 0}, yeni {head['runs']} (sıra ABBA, değerler turların medyanı)."
                     f" Turlar arası yayılım: önceki %{base['spreadPct'] if base else 0:.1f}, yeni %{head['spreadPct']:.1f}.")
        if max(head["spreadPct"], base["spreadPct"] if base else 0) > tol:
            lines.append(f"Not: yayılım toleranstan (%{tol:g}) büyük; bu makinede ölçüm gürültülü, sonuç dikkatle okunmalı.")
        if (base and base["failed"]) or head["failed"]:
            lines.append(f"Başarısız tur: önceki {base['failed'] if base else 0}, yeni {head['failed']}.")
    text = "\n".join(lines) + "\n"
    if args.report:
        Path(args.report).write_text(text, encoding="utf-8")
    if args.json:
        Path(args.json).write_text(json.dumps({"verdict": verdict, "reason": reason, "tolerancePct": tol, "base": base,
                                               "head": head}, ensure_ascii=False, indent=2), encoding="utf-8")
    print(text)
    return 0 if verdict == "GECTI" else 1


def main():
    # Windows konsolu cp1254: rapordaki ✅/❌ print()'i çökertmesin (run_local.ps1 compare adımı).
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("fetch-mods")
    f.add_argument("dest")
    r = sub.add_parser("run")
    r.add_argument("--main-dir", required=True, help="portablemc ana klasörü (oyun dosyaları, örnekler)")
    r.add_argument("--variant", action="append", required=True, help="ad=hybridengine.jar (ör. base=..., head=...)")
    r.add_argument("--bench", required=True, help="pplbench jar")
    r.add_argument("--mod", action="append", default=[], help="ek mod jar'ı (Fabric API, Sodium)")
    r.add_argument("--rounds", type=int, default=3)
    r.add_argument("--resolution", default="1280x720")
    r.add_argument("--timeout", type=int, default=900, help="tek açılış için saniye")
    r.add_argument("--portablemc", default="portablemc")
    r.add_argument("--jvm", default="", help="java yolu (boşsa portablemc Mojang JVM'ini kullanır)")
    r.add_argument("--jvm-arg", action="append", default=[])
    r.add_argument("--out", required=True)
    r.add_argument("--download-only", action="store_true")
    c = sub.add_parser("compare")
    c.add_argument("--base", action="append", required=True, help="JSON dosyası ya da klasör")
    c.add_argument("--head", action="append", required=True)
    c.add_argument("--tolerance", type=float, default=0.1, help="izin verilen ortalama FPS düşüşü (yüzde)")
    c.add_argument("--report", help="Markdown rapor yolu")
    c.add_argument("--json", help="özet JSON yolu")
    c.add_argument("--note", default="", help="rapora eklenecek açıklama satırı")
    a = ap.parse_args()
    if a.cmd == "fetch-mods":
        fetch_mods(Path(a.dest))
        return 0
    if a.cmd == "run":
        return run(a)
    return compare(a)


if __name__ == "__main__":
    sys.exit(main())
