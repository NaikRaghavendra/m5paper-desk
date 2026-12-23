#!/usr/bin/env python3
"""Build large German->English word list: FreeDict deu-eng (CC-BY-SA/GPL) x hermitdave frequency list.
Usage: build_german_big.py FREEDICT.tei de_50k.txt [max_words]"""
import sys, random, re
import xml.etree.ElementTree as ET
from pathlib import Path
tei, freq = sys.argv[1], sys.argv[2]
MAXW = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
REV = sys.argv[4] if len(sys.argv) > 4 else None
ns = "{http://www.tei-c.org/ns/1.0}"
ART = {"masc": "der", "fem": "die", "neut": "das"}
entries = {}
for _, el in ET.iterparse(tei):
    if el.tag != ns + "entry":
        continue
    orth = el.findtext(f"{ns}form/{ns}orth") or ""
    pos = el.findtext(f"{ns}gramGrp/{ns}pos") or ""
    gen = el.findtext(f"{ns}gramGrp/{ns}gen") or ""
    trans = []
    for cit in el.iter(ns + "cit"):
        if cit.get("type") != "trans":
            continue
        for q in cit.iter(ns + "quote"):
            t = (q.text or "").strip()
            if t and t not in trans and len(t) < 32 and "," not in t and "(" not in t:
                trans.append(t)
    if orth and trans and re.fullmatch(r"[A-Za-zÄÖÜäöüß-]+", orth):
        entries.setdefault(orth.lower(), []).append((orth, pos, gen, trans))
    el.clear()
# Reverse-support: english word -> set of lowercase German words that list it as a translation
rev = {}
if REV:
    for _, el in ET.iterparse(REV):
        if el.tag != ns + "entry":
            continue
        e = (el.findtext(f"{ns}form/{ns}orth") or "").lower()
        for cit in el.iter(ns + "cit"):
            if cit.get("type") == "trans":
                for q in cit.iter(ns + "quote"):
                    g = (q.text or "").strip().lower()
                    if g:
                        rev.setdefault(e, set()).add(g)
        el.clear()
rows, seen = [], set()
for line in open(freq, encoding="utf-8"):
    w = line.split()[0]
    if len(w) < 4 or w in seen or w not in entries:
        continue
    cands = entries[w]
    pick = next((c for c in cands if c[1] == "n" and c[0][0].isupper() and c[2] in ART), None) \
        or next((c for c in cands if c[1] in ("v", "adj", "adv")), None)
    if not pick:
        continue
    orth, pos, gen, trans = pick
    if trans[0][0].isupper() or len(trans) > 12:
        continue  # proper noun / abbreviation
    if REV:
        trans = [t for t in trans if "sth" not in t and "sb" not in t and "." not in t
                 and (w in rev.get(t.lower().removeprefix("to "), ()) or w in rev.get(t.lower(), ()))]
        if not trans:
            continue
    trans = trans[:3]
    eng = ", ".join(trans[:3])
    if pos == "n":
        art, p = ART[gen], "noun"
    elif pos == "v":
        art, p = "", "verb"; eng = "to " + trans[0] if len(trans) == 1 else "to " + ", to ".join(trans[:2])
    else:
        art, p = "", {"adj": "adjective", "adv": "adverb"}[pos]
    seen.add(w)
    rows.append((art, orth, p, eng, "", ""))
    if len(rows) >= MAXW:
        break
random.Random(7).shuffle(rows)
root = Path(__file__).resolve().parent
out = root / "german_big.tsv"
out.write_text("".join("\t".join(r) + "\n" for r in rows), encoding="utf-8")
print(len(rows), "words ->", out)
