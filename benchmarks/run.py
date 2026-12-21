"""Run selected modes on local, hash-checked inputs. Never alter recorded logs."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import random
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("suite", choices=["text", "images"])
parser.add_argument("inputs", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--build", type=Path, default=root.parent / "build")
parser.add_argument("--rounds", type=int, default=3)
parser.add_argument("--modes", nargs="+")
args = parser.parse_args()
if args.rounds < 1:
    parser.error("Use at least one round")
if args.suite == "text":
    manifest = json.loads((root / "raw/text/held-out-files.json").read_text())
    files = {p.removeprefix("publish/data/"): m["sha"] for p, m in manifest.items()}
    binary = str(args.build / "arym")
    modes = {k: ([binary, k], [binary, "d"]) for k in ("dense", "shared", "turbo")}
else:
    hashes = (root / "raw/images/hashes.txt").read_text().splitlines()
    files = {name: sha for sha, name in map(str.split, hashes)}
    modes = {}
    for k in ("rans", "color", "blend", "lift", "stripe", "bands", "fast", "rapid"):
        binary = str(args.build / ("arym-" + k))
        modes[k] = ([binary, "c"], [binary, "d"])
    for n in range(1, 8):
        modes[f"jxl{n}"] = (["cjxl", "-d", "0", "-e", str(n), "--num_threads=3"],
                             ["djxl", "--num_threads=3"])
order = args.modes or list(modes)
if set(order) - modes.keys() or len(set(order)) != len(order):
    parser.error("Choose distinct modes from " + ", ".join(modes))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def timed(cmd, source, dest):
    start = time.perf_counter()
    subprocess.run([*cmd, source, dest], check=True, stdout=subprocess.DEVNULL)
    return time.perf_counter() - start


for name, sha in files.items():
    if digest(args.inputs / name) != sha:
        raise ValueError(f"Input differs from manifest: {name}")
args.output.parent.mkdir(parents=True, exist_ok=True)
with args.output.open("x", newline="") as out, tempfile.TemporaryDirectory() as tmp:
    writer = csv.writer(out)
    writer.writerow(["round", "mode", "file", "bytes", "encode_s", "decode_s",
                     "archive_sha256", "verified"])
    for i in range(args.rounds):
        random.Random(110 + i).shuffle(order)
        for mode in order:
            enc, dec = modes[mode]
            for name, sha in files.items():
                src = args.inputs / name
                archive = Path(tmp) / "archive.jxl" if mode.startswith("jxl") else Path(tmp) / "archive"
                restored = Path(tmp) / ("out.ppm" if args.suite == "images" else "out")
                et = timed(enc, src, archive)
                dt = timed(dec, archive, restored)
                ok = digest(restored) == sha
                writer.writerow([i, mode, name, archive.stat().st_size, et, dt, digest(archive), ok])
                out.flush()
                if not ok:
                    raise ValueError(f"Decode mismatch for {mode} on {name}")
                archive.unlink()
                restored.unlink()
