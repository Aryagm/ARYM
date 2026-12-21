"""Verify immutable logs, then reconstruct the text and image frontiers without any codecs."""
import csv
import hashlib
import json
import math
import runpy
from pathlib import Path
from statistics import geometric_mean, median

root = Path(__file__).resolve().parent
raw = root / "raw"
text = raw / "text"


def check(ok, label):
    if not ok:
        raise ValueError(label)


def read(path):
    with path.open(newline="") as f:
        return list(csv.DictReader(f))


digests = (root / "SHA256SUMS").read_text().splitlines()
paths = set()
for line in digests:
    digest, name = line.split("  ", 1)
    file = root / name
    check(hashlib.sha256(file.read_bytes()).hexdigest() == digest, name)
    paths.add(file)
check(paths == {p for p in raw.rglob("*") if p.is_file()}, "raw inventory")
manifest = json.loads((text / "manifest.json").read_text())
held = json.loads((text / "held-out-files.json").read_text())
training = {v["sha"] for v in manifest.values() if "Original23" in v["groups"]}
check(len(training) == 23 and len(held) == 12, "dataset size")
check(held == {k: v for k, v in manifest.items() if v["sha"] not in training}, "split")
groups = {}
for k, v in held.items():
    groups.setdefault(v["groups"][0], []).append(k)
check(sorted(map(len, groups.values())) == [1, 1, 1, 9], "groups")
runs = {}
for r in read(text / "raw.csv"):
    key = r["codec"], r["file"], int(r["round"])
    check(key not in runs and r["verified"] == "1", key)
    check(int(r["input"]) == manifest[key[1]]["size"], key)
    runs[key] = r
scores = {}
for codec in json.loads((text / "commands.json").read_text()):
    speeds, ratios = [], []
    rounds = 1 if codec in {"Zstd19", "XZ6", "Brotli11", "ZPAQ5", "bzip2-9"} else 3
    for files in groups.values():
        trials = [[runs[codec, f, i] for f in files] for i in range(rounds)]
        size = sum(manifest[f]["size"] for f in files)
        archives = {sum(int(r["archive"]) for r in trial) for trial in trials}
        check(len(archives) == 1, codec)
        seconds = sum(median(sum(float(r[k]) for r in trial) for trial in trials)
                      for k in ("enc_s", "dec_s"))
        speeds.append(size / 1e6 / seconds)
        ratios.append(size / archives.pop())
    scores[codec] = geometric_mean(speeds), geometric_mean(ratios)
expected = read(root / "derived/refine-pareto.csv")
check(set(scores) == {r["setting"] for r in expected}, "codec list")
for r in expected:
    k = r["setting"]
    x, y = scores[k]
    front = not any(a >= x and b >= y and (a > x or b > y) for a, b in scores.values())
    check(math.isclose(x, float(r["geomean_roundtrip_MBps"])) and
          math.isclose(y, float(r["geomean_ratio"])) and
          str(front) == r["combined_frontier"], k)
    print(f"{k:12} {x:8.3f} MB/s   {y:.4f}x  {'frontier' if front else ''}")
print(f"Verified {len(paths)} log files, {len(runs)} text observations and {len(scores)} scores.")

runpy.run_path(str(root / "audit_images.py"))
