from pathlib import Path
import csv, statistics, math

root = Path(__file__).resolve().parent
raw = root / "raw/images-rerun"
derived = root / "derived/images"
if not __debug__:
    raise RuntimeError("Run without Python optimization to enable validation")
assert (raw / "hashes.txt").read_bytes() == (
    root / "raw/images/hashes.txt"
).read_bytes()

names = {
    "quad": "ARYM rANS",
    "color": "ARYM Color",
    "blend": "ARYM Blend",
    "lift": "ARYM Lift",
    "fast": "ARYM Fast",
    "rapid": "ARYM Rapid",
    "stripe": "ARYM Stripes",
    "bands": "ARYM Bands",
    **{f"JXL{i}": f"JPEG XL e{i}" for i in range(1, 8)},
    "JXL2t18": "JPEG XL e2 (18T)",
    "JXL3t18": "JPEG XL e3 (18T)",
    "WebP": "WebP m1",
    "PNG": "PNG",
}
single = {"JXL4", "JXL5", "JXL6", "JXL7", "WebP", "PNG"}
chart_keys = [
    k
    for k in names
    if k not in ("stripe", "bands", "JXL2t18", "JXL3t18", "PNG", "WebP")
]
files = [line.split()[1] for line in (raw / "hashes.txt").read_text().splitlines()]
rows = {}
rounds = []
for k, name in names.items():
    trials = []
    for r in range(1, 2 if k in single else 4):
        src = raw / (k + ("" if r == 1 else "-" + str(r)) + ".csv")
        with src.open(newline="") as f:
            data = list(csv.DictReader(f))
        assert [a["file"] for a in data] == files and all(
            a["verified"] == "True" for a in data
        )
        pixels = sum(int(a["pixels"]) for a in data)
        assert pixels == 156870488
        sizes = [int(a["bytes"]) for a in data]
        if r > 1:
            assert sizes == first
        first = sizes
        enc, dec = [
            sum(float(a[key]) for a in data) for key in ("encode_s", "decode_s")
        ]
        trials.append((enc, dec))
        rounds.append(
            dict(
                codec=name,
                run=r,
                bytes=sum(sizes),
                encode_s=enc,
                decode_s=dec,
                verified=len(data),
            )
        )
    enc, dec = map(statistics.median, zip(*trials))
    rows[k] = dict(
        codec=name,
        bytes=sum(sizes),
        ratio=3 * pixels / sum(sizes),
        bpp=8 * sum(sizes) / pixels,
        MPs=pixels / 1e6 / enc,
        decode_MPs=pixels / 1e6 / dec,
        encode_s=enc,
        decode_s=dec,
        runs=len(trials),
        min_MPs=pixels / 1e6 / max(t[0] for t in trials),
        max_MPs=pixels / 1e6 / min(t[0] for t in trials),
    )


def frontier(keys):
    keys = list(keys)
    return sorted(
        [
            k
            for k in keys
            if not any(
                rows[j]["bytes"] <= rows[k]["bytes"]
                and rows[j]["MPs"] >= rows[k]["MPs"]
                and (
                    rows[j]["bytes"] < rows[k]["bytes"]
                    or rows[j]["MPs"] > rows[k]["MPs"]
                )
                for j in keys
            )
        ],
        key=lambda k: rows[k]["MPs"],
    )


chart_front = frontier(chart_keys)
all_front = frontier(rows)
for k, r in rows.items():
    r.update(
        frontier_all=k in all_front,
        frontier_three_workers=k in chart_front if k in chart_keys else "",
    )

assert len(rounds) == 45 and sum(r["verified"] for r in rounds) == 630
for path, data in [("summary.csv", list(rows.values())), ("rounds.csv", rounds)]:
    with (derived / path).open(newline="") as f:
        expected = list(csv.DictReader(f))
    assert len(expected) == len(data), path
    for actual, stored in zip(data, expected):
        assert actual.keys() == stored.keys()
        for key, v in actual.items():
            if isinstance(v, float):
                assert math.isclose(v, float(stored[key]), rel_tol=1e-12), (
                    path,
                    key,
                    v,
                )
            else:
                assert str(v) == stored[key], (path, key, v)
print(
    "Verified 630 image observations, 45 rounds, 19 settings and both image frontiers."
)
