from pathlib import Path
import csv, math, subprocess

P = Path(__file__).resolve().parent
variants = {"Dense", "Shared", "Turbo"}
points = {
    r["setting"]: (float(r["geomean_roundtrip_MBps"]), float(r["geomean_ratio"]))
    for r in csv.DictReader((P / "derived/refine-pareto.csv").open())
}


def frontier(names):
    best = 0
    out = []
    for n in sorted(names, key=points.get, reverse=True):
        if points[n][1] > best:
            out.append(n)
            best = points[n][1]
    return out[::-1]


old = frontier(points.keys() - variants)
new = frontier(points)
extension = new[: new.index("XZ6") + 1]
assert extension == ["ZPAQ5", "Dense", "Shared", "Turbo", "XZ6"]
bg = "#faf8f1"
ink = "#242333"
mut = "#575660"
purple = "#773d97"
green = "#397969"
s = [
    f'<svg xmlns="http://www.w3.org/2000/svg" width="1500" height="1100" viewBox="0 0 1500 1100"><rect width="100%" height="100%" fill="{bg}"/>'
]


def text(x, y, t, size=26, c=ink, b=False, a="start", rot=0):
    s.append(
        f'<text transform="translate({x} {y}) rotate({rot})" font-family="Avenir Next, Arial" font-weight="{700 if b else 400}" font-size="{size}" text-anchor="{a}" fill="{c}">{t}</text>'
    )


def line(x, y, u, v, c="#cac8c1", w=1.3, d="none"):
    s.append(
        f'<path d="M{x} {y}L{u} {v}" stroke="{c}" stroke-width="{w}" stroke-linecap="round" stroke-dasharray="{d}" fill="none"/>'
    )


L, R, T, B = 142, 1432, 160, 956
X = lambda v: L + (R - L) * math.log(v / 0.23) / math.log(205 / 0.23)
Y = lambda v: T + (B - T) * (8.65 - v) / 6.65
xy = lambda n: (X(points[n][0]), Y(points[n][1]))
text(750, 70, "Lossless compression frontier", 46, ink, False, "middle")
text(
    750,
    115,
    "enwik8 · Canterbury Corpus (9 files) · bible.txt · twitter.json",
    25,
    mut,
    False,
    "middle",
)
for v in range(2, 9):
    y = Y(v)
    line(L, y, R, y)
    text(L - 22, y + 9, f"{v}×", 26, ink, False, "end")
for v in [0.3, 1, 3, 10, 30, 100]:
    x = X(v)
    line(x, B, x, B + 8, mut)
    text(x, B + 43, v, 26, ink, False, "middle")
line(L, T, L, B, mut, 1.8)
line(L, B, R, B, mut, 1.8)
text(50, 560, "Compression ratio", 30, ink, True, "middle", -90)
text(785, 1060, "Round-trip speed (MB/s, log scale)", 30, ink, True, "middle")


def poly(names):
    return " ".join(f"{x},{y}" for x, y in map(xy, names))


area = extension + old[old.index(extension[0]) + 1 : old.index(extension[-1])][::-1]
s.append(f'<polygon points="{poly(area)}" fill="#d9b9e7"/>')
s.append(
    f'<polyline points="{poly(old)}" fill="none" stroke="#46424b" stroke-width="3.3" stroke-linecap="round" stroke-dasharray="2 10"/>'
)
s.append(
    f'<polyline points="{poly(extension)}" fill="none" stroke="#ac60be" stroke-width="5.5" stroke-linejoin="round"/>'
)
labels = {
    "ZPAQ5": ("ZPAQ 5", 17, -15),
    "Brotli11": ("Brotli 11", -14, 39),
    "XZ6": ("XZ 6", 17, -17),
    "PPMd6": ("PPMd 6", 0, 65),
    "bzip2-9": ("bzip2 -9", 18, -15),
    "Zstd3-T4": ("Zstd 3 · 4 threads", 60, -104),
    "LZ4": ("LZ4", -23, 11),
    "Zstd3": ("Zstd 3", -20, 38),
    "Zstd19": ("Zstd 19", -20, 4),
    "gzip9": ("gzip 9", -19, 11),
}
assert set(labels) == set(points) - variants


def mark(x, y, kind):
    if kind == "refine":
        s.append(
            f'<circle cx="{x}" cy="{y}" r="13" fill="#9754ab" stroke="#683678" stroke-width="2"/>'
        )
    elif kind == "old":
        s.append(
            f'<rect x="{x-10}" y="{y-10}" width="20" height="20" fill="#659987" stroke="#326957" stroke-width="1.7"/>'
        )
    else:
        s.append(
            f'<path d="M{x} {y-13}l13 13 -13 13 -13 -13Z" fill="#76b5cc" stroke="#387088" stroke-width="1.6"/>'
        )


for n, (name, dx, dy) in labels.items():
    x, y = xy(n)
    mark(x, y, "old" if n in old else "other")
    if n == "Zstd3-T4":
        line(x, y - 16, x, y - 88, mut, 1.4)
    text(
        x + dx,
        y + dy,
        name,
        25,
        ink if n in old else mut,
        False,
        "start" if dx > 0 and n != "Zstd3-T4" else "middle" if not dx else "end",
    )
for name in ("Dense", "Shared", "Turbo"):
    x, y = xy(name)
    mark(x, y, "refine")
for name, dx, dy, anchor in [("Dense", -77, -99, "end"), ("Shared", 8, -103, "middle")]:
    x, y = xy(name)
    speed, ratio = points[name]
    line(x, y - 15, x + dx, y + dy + 40, purple, 1.7)
    text(x + dx, y + dy, "ARYM " + name, 29, purple, True, anchor)
    text(
        x + dx, y + dy + 32, f"{ratio:.2f}× · {speed:.2f} MB/s", 23, mut, False, anchor
    )
x, y = xy("Turbo")
speed, ratio = points["Turbo"]
xs, xr = points["XZ6"]
text(x + 34, y - 32, "ARYM Turbo", 31, purple, True)
text(x + 34, y + 3, f"{ratio:.2f}× · {speed:.2f} MB/s", 25, ink, True)
s.append(f'<rect x="175" y="705" width="420" height="119" fill="{bg}"/>')
for j, (title, color, dash) in enumerate(
    [
        ("Baseline frontier", ink, "2 10"),
        ("Frontier with ARYM", "#ac60be", "none"),
    ]
):
    y = 741 + 46 * j
    if dash:
        line(206, y, 274, y, color, 3.4 if j == 0 else 5, dash)
    else:
        mark(240, y, "other")
    text(295, y + 8, title, 24, ink)
svg = P.parent / "docs/text.svg"
svg.write_text("".join(s) + "</svg>")
subprocess.run(
    ["rsvg-convert", "-w", "2400", "-o", str(svg.with_suffix(".png")), str(svg)],
    check=True,
)
