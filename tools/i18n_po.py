#!/usr/bin/env python3
"""Launcher çeviri dosyaları (launcher/i18n/*.po, gettext biçimi) için araç. Weblate/Crowdin bu dosyaları doğrudan okur.

  update  : launcher/src içindeki T("...") / Ts("...") metinlerini toplar (tools/gen_i18n.cmake ile aynı kural),
            launcher/i18n/ppl.pot şablonunu yazar ve her <dil>.po dosyasına yeni metinleri boş çeviriyle ekler.
            Kaynakta artık olmayan metinler silinmez, "#~" (eski) olarak işaretlenir.
  check   : her .po için çevrilmiş / eksik sayısını yazar; printf belirteçleri (%d, %s ...) kaynakla aynı mı bakar.
            --require <dil> verilirse o dilde eksik ya da hatalı çeviri varsa çıkış kodu 1 (CI: --require en).

Kaynak dil Türkçedir: msgid = Türkçe metin, msgstr = çeviri. Boş msgstr = çevrilmedi (launcher o metin için
Google çevirisine düşer). "#, fuzzy" işaretli girdiler kullanılmaz.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "launcher", "src")
DIR = os.path.join(ROOT, "launcher", "i18n")
SPEC = re.compile(r"%(?:%|[-+#0]*\d*(?:\.\d+)?(?:ll|l|h)?[diouxXfFeEgGsScp])")


def sources():
    out = set()
    for name in sorted(os.listdir(SRC)):
        if not name.endswith((".cpp", ".h")):
            continue
        text = open(os.path.join(SRC, name), encoding="utf-8").read()
        for m in re.finditer(r'[^A-Za-z0-9_]Ts?\("([^"]*)"\)', text):
            s = m.group(1).split("##")[0]
            if re.search("[A-Za-z]", s):
                out.add(s.replace("\\\\", "\\"))  # C kaçışı: kaynakta yalnızca \\ kullanılır
    return sorted(out, key=lambda s: s.encode("utf-8"))


def esc(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t")


def unesc(s):
    return re.sub(r'\\(.)', lambda m: {"n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), s)


def read_po(path):
    """[(msgid, msgstr, fuzzy, obsolete)] ve başlık."""
    entries, header = [], ""
    if not os.path.exists(path):
        return header, entries
    cur, fuzzy, obsolete, field = None, False, False, None
    def flush():
        nonlocal cur
        if cur is not None:
            if cur["id"] == "":
                pass
            else:
                entries.append((cur["id"], cur["str"], cur["fuzzy"], cur["obs"]))
        cur = None
    hdr = []
    for raw in open(path, encoding="utf-8"):
        line = raw.rstrip("\n")
        obs = line.startswith("#~ ")
        if obs:
            line = line[3:]
        if line.startswith("#,") and "fuzzy" in line:
            fuzzy = True
            continue
        if line.startswith("#") or not line.strip():
            continue
        m = re.match(r'(msgid|msgstr) "(.*)"$', line)
        if m:
            if m.group(1) == "msgid":
                flush()
                cur = {"id": unesc(m.group(2)), "str": "", "fuzzy": fuzzy, "obs": obs}
                fuzzy = False
            else:
                cur["str"] = unesc(m.group(2))
            field = m.group(1)
            continue
        m = re.match(r'"(.*)"$', line)
        if m and cur is not None:
            cur["id" if field == "msgid" else "str"] += unesc(m.group(1))
    if cur is not None and cur["id"] == "":
        header = cur["str"]
    flush()
    return header, entries


def write_po(path, lang, entries, srcs):
    have = {e[0]: e for e in entries}
    lines = ['msgid ""', 'msgstr ""', '"Project-Id-Version: Photon Pulse Launcher\\n"',
             '"Language: %s\\n"' % lang, '"MIME-Version: 1.0\\n"', '"Content-Type: text/plain; charset=UTF-8\\n"',
             '"Content-Transfer-Encoding: 8bit\\n"', ""]
    for s in srcs:
        e = have.get(s)
        if e and e[2]:
            lines.append("#, fuzzy")
        lines += ['msgid "%s"' % esc(s), 'msgstr "%s"' % esc(e[1] if e else ""), ""]
    for e in entries:
        if e[0] not in set(srcs) and e[1]:
            lines += ['#~ msgid "%s"' % esc(e[0]), '#~ msgstr "%s"' % esc(e[1]), ""]
    open(path, "w", encoding="utf-8", newline="\n").write("\n".join(lines))


def problems(src, tr):
    if SPEC.findall(src) != SPEC.findall(tr):
        return "printf belirteçleri farklı"
    if src.endswith(" ") != tr.endswith(" ") or src.endswith(":") != tr.endswith(":"):
        return "sondaki boşluk/iki nokta farklı"
    return None


def cmd_update():
    srcs = sources()
    os.makedirs(DIR, exist_ok=True)
    write_po(os.path.join(DIR, "ppl.pot"), "", [], srcs)
    for name in sorted(os.listdir(DIR)):
        if name.endswith(".po"):
            _, entries = read_po(os.path.join(DIR, name))
            write_po(os.path.join(DIR, name), name[:-3], [e for e in entries], srcs)
    print("%d metin" % len(srcs))
    return 0


def cmd_check(require):
    srcs = sources()
    bad_req = 0
    for name in sorted(os.listdir(DIR)):
        if not name.endswith(".po"):
            continue
        lang = name[:-3]
        _, entries = read_po(os.path.join(DIR, name))
        tr = {e[0]: e[1] for e in entries if not e[2] and not e[3] and e[1]}
        missing = [s for s in srcs if s not in tr]
        wrong = [(s, problems(s, tr[s])) for s in srcs if s in tr and problems(s, tr[s])]
        print("%s: %d/%d çevrili, %d eksik, %d hatalı" % (lang, len(srcs) - len(missing), len(srcs), len(missing), len(wrong)))
        for s, why in wrong:
            print("  HATALI (%s): %s" % (why, s))
        if lang in require:
            for s in missing:
                print("  EKSİK: %s" % s)
            bad_req += len(missing) + len(wrong)
    return 1 if bad_req else 0


def main():
    a = sys.argv[1:]
    if a[:1] == ["update"]:
        return cmd_update()
    if a[:1] == ["check"]:
        req = [a[i + 1] for i in range(len(a) - 1) if a[i] == "--require"]
        return cmd_check(req)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
