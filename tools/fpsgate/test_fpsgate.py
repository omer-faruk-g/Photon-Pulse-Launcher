#!/usr/bin/env python3
"""fpsgate.py compare birim testleri (python3 tools/fpsgate/test_fpsgate.py)."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def result(avg, he="7.1.2", error=None, frames=1000):
    seg = lambda f: {"name": "", "plannedSeconds": 20, "frames": frames, "seconds": 20, "avgFps": f, "p50Ms": 1000 / f,
                     "p99Ms": 2000 / f, "low1Fps": f / 2, "low01Fps": f / 3}
    d = {"schema": "pplbench/1", "hybridengine": he, "mc": "1.21.7", "glRenderer": "llvmpipe", "os": "Linux",
         "cpuThreads": "4", "window": "854x480", "settings": {"renderDistance": "12"},
         "segments": [dict(seg(avg), name=n) for n in ("sabit", "yorunge", "duz_ucus")], "total": seg(avg)}
    if error:
        d["error"] = error
    return d


def gate(base, head, tol=0.1):
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        for side, vals in (("base", base), ("head", head)):
            (t / side).mkdir()
            for i, v in enumerate(vals):
                (t / side / f"r{i}.json").write_text(json.dumps(v))
        p = subprocess.run([sys.executable, "-I", str(HERE / "fpsgate.py"), "compare", "--base", str(t / "base"), "--head",
                            str(t / "head"), "--tolerance", str(tol), "--json", str(t / "s.json")],
                           capture_output=True, text=True, encoding="utf-8")
        return p.returncode, json.loads((t / "s.json").read_text(encoding="utf-8")), p.stdout


def check(name, cond, out=""):
    print(("ok   " if cond else "FAIL ") + name)
    if not cond:
        print(out)
        sys.exit(1)


code, s, out = gate([result(100), result(101), result(99)], [result(110), result(108), result(111)])
check("artış geçer ve kazanç yazılır", code == 0 and "+10.00%" in out and "arttı" in s["reason"], out)
code, s, out = gate([result(1000)] * 3, [result(999.5)] * 3)
check("%0,05 düşüş tolerans (%0,1) içinde geçer", code == 0, out)
code, s, out = gate([result(1000)] * 3, [result(998)] * 3)
check("%0,2 düşüş kalır", code == 1 and s["verdict"] == "KALDI", out)
code, s, out = gate([result(100)] * 3, [result(98)] * 3)
check("eski %3 sınırında geçen %2 düşüş artık kalır", code == 1, out)
code, s, out = gate([result(100)] * 3, [result(100), result(50), result(101)])
check("medyan tek kötü turu yutar", code == 0, out)
code, s, out = gate([result(100)] * 2, [result(100, error="zaman asimi")] * 2)
check("yeni sürümde ölçüm yoksa kalır", code == 1, out)
code, s, out = gate([result(100, error="x")], [result(90)])
check("önceki ölçüm yoksa geçer (kıyas yok)", code == 0 and "kıyas yok" in s["reason"], out)
code, s, out = gate([result(100)] * 3, [result(100)] * 3)
check("eşit FPS geçer", code == 0, out)
print("hepsi geçti")
