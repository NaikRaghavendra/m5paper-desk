#!/usr/bin/env python3
"""Download all 700 Bhagavad Gita verses (vedicscriptures.github.io) into tools/gita_full.json."""
import json, re, sys, urllib.request
from concurrent.futures import ThreadPoolExecutor
COUNTS = [47,72,43,42,29,47,30,28,34,42,55,20,35,27,20,24,28,78]
def get(cv):
    c, v = cv
    for _ in range(4):
        try:
            d = json.load(urllib.request.urlopen(f"https://vedicscriptures.github.io/slok/{c}/{v}/", timeout=30))
            et = (d.get("siva") or {}).get("et") or (d.get("purohit") or {}).get("et") or (d.get("gambir") or {}).get("et") or ""
            et = re.sub(r"^\s*\d+\.\d+(-\d+)?\s*", "", et).strip()
            return dict(chapter=c, verse=v, devanagari=d["slok"].strip(), iast=d.get("transliteration", ""), meaning=et)
        except Exception as e:
            err = e
    print("FAIL", c, v, err, file=sys.stderr)
    return None
jobs = [(c+1, v+1) for c, n in enumerate(COUNTS) for v in range(n)]
with ThreadPoolExecutor(8) as ex:
    res = [r for r in ex.map(get, jobs) if r and r["meaning"]]
json.dump(res, open(__file__.replace("fetch_gita.py", "gita_full.json"), "w"), ensure_ascii=False)
print(len(res), "verses of", len(jobs))
