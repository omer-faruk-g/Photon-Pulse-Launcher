#!/usr/bin/env python3
"""HybridEngine Lite ad tablosu araci (mod/core/src/main/resources/hybridengine/lite-names.txt).

  check [--cache DIR]       : her Fabric surumunun (1.14 - 1.21.11) intermediary eslestirmesinde (FabricMC/intermediary,
                              GitHub) tablodaki 'i' satirlarini arar; hangi anahtarin hangi satirla cozuldugunu yazar.
                              Zorunlu anahtar cozulmezse cikis kodu 1.
  gen-legacy [--cache DIR]  : Legacy Fabric surumleri (1.3.2 - 1.13.2) icin 'l:<surum>' satirlarini uretir ve tabloya yazar.
                              Kaynak: Legacy-Fabric/yarn 1.3.2 kok adlari (gen1 intermediary kimlikleri surumler arasi
                              sabittir) + Legacy-Fabric/Legacy-Intermediaries <surum>.tiny (official <-> gen1).
Ag: yalnizca raw.githubusercontent.com. Indirilen dosyalar --cache klasorunde tutulur.
"""
import os
import re
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = os.path.join(ROOT, "mod", "core", "src", "main", "resources", "hybridengine", "lite-names.txt")

MODERN = ("1.14 1.14.1 1.14.2 1.14.3 1.14.4 1.15 1.15.1 1.15.2 1.16 1.16.1 1.16.2 1.16.3 1.16.4 1.16.5 1.17 1.17.1 "
          "1.18 1.18.1 1.18.2 1.19 1.19.1 1.19.2 1.19.3 1.19.4 1.20 1.20.1 1.20.2 1.20.3 1.20.4 1.20.5 1.20.6 "
          "1.21 1.21.1 1.21.2 1.21.3 1.21.4 1.21.5 1.21.6 1.21.7 1.21.8 1.21.9 1.21.10 1.21.11").split()
LEGACY = "1.3.1 1.3.2 1.4.2 1.4.4 1.4.5 1.4.6 1.4.7 1.5.1 1.5.2 1.6.1 1.6.2 1.6.4 1.7.2 1.7.3 1.7.4 1.7.5 1.7.6 1.7.7 1.7.8 1.7.9 1.7.10 1.8 1.8.1 1.8.2 1.8.3 1.8.4 1.8.5 1.8.6 1.8.7 1.8.8 1.8.9 1.9.4 1.10.2 1.11.2 1.12.2 1.13.2".split()  # meta.legacyfabric.net kararli surumleri

# Lite'in calismasi icin her surumde cozulmesi gereken anahtarlar (geri kalanlar istege bagli: yoksa o ozellik kapanir).
REQUIRED_MODERN = ["mc.get", "mc.window", "win.handle", "mc.screen", "mc.player", "mc.font"]
OPTIONAL_GROUPS = {"command": ["cmd", "chat"], "debug": ["opt.debug", "dbg.shown"]}


def fetch(cache, name, url):
    os.makedirs(cache, exist_ok=True)
    path = os.path.join(cache, name)
    if not os.path.exists(path) or os.path.getsize(path) == 0:
        with urllib.request.urlopen(url, timeout=60) as r, open(path + ".tmp", "wb") as f:
            f.write(r.read())
        os.replace(path + ".tmp", path)
    return path


def read_table():
    rows = []
    with open(TABLE, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            p = line.split("\t")
            if len(p) != 6:
                raise SystemExit("bozuk satir: " + line)
            rows.append(p)
    return rows


class Tiny1:
    """tiny v1 'official intermediary': uye dizini intermediary adlariyla (ya da official adlariyla)."""

    def __init__(self, path):
        self.cls = {}  # official -> intermediary
        raw_m, raw_f = [], []
        with open(path, encoding="utf-8") as f:
            for line in f:
                p = line.rstrip("\n").split("\t")
                if p[0] == "CLASS":
                    self.cls[p[1]] = p[2]
                elif p[0] == "METHOD":
                    raw_m.append(p[1:])
                elif p[0] == "FIELD":
                    raw_f.append(p[1:])
        self.inv = {v: k for k, v in self.cls.items()}
        self.methods, self.fields = {}, {}
        self.off_methods, self.off_fields = {}, {}
        for owner, desc, name, inter in raw_m:
            io = self.cls.get(owner, owner)
            idesc = self.map_desc(desc)
            self.methods.setdefault((io, inter), set()).add(idesc)
            self.off_methods[(io, inter, idesc)] = (owner, name, desc)
        for owner, desc, name, inter in raw_f:
            io = self.cls.get(owner, owner)
            self.fields[(io, inter)] = self.map_desc(desc)
            self.off_fields[(io, inter)] = (owner, name, desc)

    def map_desc(self, d):
        return re.sub(r"L([^;]+);", lambda m: "L" + self.cls.get(m.group(1), m.group(1)) + ";", d)

    def has(self, kind, owner, name, desc):
        if owner not in self.inv:
            return False
        if kind == "c":
            return True  # kuruculari tiny listelemez; sinifin varligi yeterli
        if kind in ("f", "sf"):
            return (owner, name) in self.fields and (desc == "" or self.fields[(owner, name)] == desc)
        params = desc.split(")")[0] + ")"
        return any(d.startswith(params) for d in self.methods.get((owner, name), ()))


def cmd_check(cache):
    rows = [r for r in read_table() if r[1] == "i"]
    keys = []
    for r in rows:
        if r[0] not in keys:
            keys.append(r[0])
    bad = 0
    print("surum    " + " ".join(k[:11].ljust(11) for k in keys))
    for v in MODERN:
        t = Tiny1(fetch(cache, "fi-" + v + ".tiny",
                        "https://raw.githubusercontent.com/FabricMC/intermediary/master/mappings/" + v + ".tiny"))
        got = {}
        for r in rows:
            k, _, kind, owner, name, desc = r
            if k in got:
                continue
            if t.has(kind, "net/minecraft/" + owner, name, desc):
                got[k] = [x for x in rows if x[0] == k].index(r) + 1
        cells = []
        for k in keys:
            cells.append(("#%d" % got[k] if k in got else "-").ljust(11))
        missing = [k for k in REQUIRED_MODERN if k not in got]
        for g, ks in OPTIONAL_GROUPS.items():
            if not any(k in got for k in ks):
                missing.append(g)
        if v not in ("1.14", "1.14.1", "1.14.2", "1.14.3", "1.14.4") and "draw" not in got:
            missing.append("draw")
        if missing:
            bad += 1
        print(v.ljust(9) + " ".join(cells) + ("   EKSIK: " + ",".join(missing) if missing else ""))
    print("sonuc: %d surum, %d eksik" % (len(MODERN), bad))
    return 1 if bad else 0


# gen1 kimlikleri (Legacy-Fabric/yarn 1.3.2 kok adlari). Minecraft sinifi 1.3.2'de karmasiz, sonra class_1600.
LEGACY_SPEC = [
    # anahtar, tur, sinif (gen1), uye (gen1), uye tanimlayici kalibi (None: alan)
    ("mc.instance", "sf", "MC", "field_3774", None),
    ("mc.font", "f", "MC", "field_3814", None),
    ("mc.screen", "f", "MC", "field_3816", None),
    ("mc.player", "f", "MC", ["field_3805", "field_10310"], None),  # 1.8'de tur degisti, yeni kimlik
    ("mc.options", "f", "MC", "field_3823", None),
    ("mc.fps", "sf", "MC", "field_3787", None),
    ("opt.debug", "f", "net/minecraft/class_347", "field_950", None),
    ("draw", "m", "net/minecraft/class_370", None, ["(Ljava/lang/String;FFI)I", "(Ljava/lang/String;III)I"]),
]


def cmd_gen_legacy(cache):
    out = []
    for v in LEGACY:
        t = Tiny1(fetch(cache, "lfi-" + v + ".tiny",
                        "https://raw.githubusercontent.com/Legacy-Fabric/Legacy-Intermediaries/master/mappings/" + v + ".tiny"))
        mc = "net/minecraft/client/Minecraft" if "net/minecraft/client/Minecraft" in t.inv else "net/minecraft/class_1600"
        for key, kind, owner, member, descs in LEGACY_SPEC:
            owner = mc if owner == "MC" else owner
            if owner not in t.inv:
                print("%s: %s sinifi yok" % (v, owner), file=sys.stderr)
                continue
            if descs is None:
                o = None
                for mid in (member if isinstance(member, list) else [member]):
                    o = o or t.off_fields.get((owner, mid))
                if not o:
                    print("%s: %s yok" % (v, key), file=sys.stderr)
                    continue
                out.append([key, "l:" + v, kind, o[0].replace("/", "."), o[1], o[2]])
                continue
            found = None
            for want in descs:
                for (io, inter, idesc), o in sorted(t.off_methods.items()):
                    if io == owner and idesc == t.map_desc(o[2]) and o[2] == want and found is None:
                        found = o
                if found:
                    break
            if not found:
                print("%s: %s yok" % (v, key), file=sys.stderr)
                continue
            out.append([key, "l:" + v, kind, found[0].replace("/", "."), found[1], found[2]])
    with open(TABLE, encoding="utf-8") as f:
        lines = [l for l in f.read().split("\n") if l and not re.match(r"^[^#\t]+\tl:", l)]
    lines.append("# Legacy Fabric (tools/lite_names.py gen-legacy ile uretildi)") if not any(
        l.startswith("# Legacy Fabric") for l in lines) else None
    lines += ["\t".join(r) for r in out]
    with open(TABLE, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("%d legacy satiri yazildi (%d surum)" % (len(out), len(LEGACY)))
    return 0


def main():
    args = sys.argv[1:]
    cache = os.path.join(ROOT, "build", "lite-maps")
    if "--cache" in args:
        i = args.index("--cache")
        cache = args[i + 1]
        del args[i:i + 2]
    if args == ["check"]:
        return cmd_check(cache)
    if args == ["gen-legacy"]:
        return cmd_gen_legacy(cache)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
