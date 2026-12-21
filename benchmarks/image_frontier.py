from pathlib import Path
import csv, math, subprocess

P = Path(__file__).resolve().parent
data = P / "derived/images/summary.csv"
rows = list(csv.DictReader(data.open()))
points = {
    r["codec"]: (float(r["MPs"]), float(r["ratio"]))
    for r in rows
    if r["frontier_three_workers"]
}


def frontier(names):
    best = 0
    seq = []
    for k in sorted(names, key=points.get, reverse=True):
        if points[k][1] > best:
            seq.append(k)
            best = points[k][1]
    return seq[::-1]


old = frontier(k for k in points if k.startswith("JPEG XL"))
new = frontier(points)
assert set(new) == {r["codec"] for r in rows if r["frontier_three_workers"] == "True"}
extension = new[new.index("JPEG XL e5") : new.index("JPEG XL e2") + 1]
assert extension[1:-1] == ["ARYM Color", "ARYM Blend", "ARYM rANS"]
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
X = lambda v: L + (R - L) * math.log(v / 2.2) / math.log(380 / 2.2)
Y = lambda v: T + (B - T) * (2.525 - v) / 0.505
xy = lambda n: (X(points[n][0]), Y(points[n][1]))
text(750, 70, "Lossless image compression frontier", 46, ink, False, "middle")
text(
    750,
    115,
    "The New Image Compression Test Set · RGB8 · 3 workers per codec",
    25,
    mut,
    False,
    "middle",
)
for v in [2.1, 2.2, 2.3, 2.4, 2.5]:
    y = Y(v)
    line(L, y, R, y)
    text(L - 22, y + 9, f"{v}×", 26, ink, False, "end")
for v in [3, 5, 10, 20, 50, 100, 200, 300]:
    x = X(v)
    line(x, B, x, B + 8, mut)
    text(x, B + 43, v, 26, ink, False, "middle")
line(L, T, L, B, mut, 1.8)
line(L, B, R, B, mut, 1.8)
text(50, 560, "Compression ratio", 30, ink, True, "middle", -90)
text(785, 1060, "Encoding speed (MP/s, log scale)", 30, ink, True, "middle")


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


for i, (dx, dy, anchor) in enumerate(
    [
        (-20, 32, "end"),
        (22, -8, "start"),
        (-12, 48, "end"),
        (-18, 45, "end"),
        (-12, 48, "end"),
        (0, -24, "middle"),
        (-5, -24, "middle"),
    ],
    1,
):
    n = f"JPEG XL e{i}"
    x, y = xy(n)
    mark(x, y, "old" if n in old else "other")
    text(x + dx, y + dy, n, 25, ink if n in old else mut, False, anchor)
for n, tx, ty in [
    ("ARYM Color", 667, 230),
    ("ARYM Blend", 895, 230),
    ("ARYM rANS", 1208, 305),
]:
    x, y = xy(n)
    speed, ratio = points[n]
    endx = tx if n != "ARYM rANS" else tx - 65
    endy = ty + 43
    length = math.hypot(endx - x, endy - y)
    line(
        x + (endx - x) * 14 / length,
        y + (endy - y) * 14 / length,
        endx,
        endy,
        purple,
        1.7,
    )
    mark(x, y, "refine")
    text(tx, ty, n, 29, purple, True, "middle")
    text(
        tx,
        ty + 33,
        f"{ratio:.3f}× · {speed:.1f} MP/s",
        23,
        ink if n == "ARYM rANS" else mut,
        n == "ARYM rANS",
        "middle",
    )
s.append(f'<rect x="175" y="705" width="420" height="119" fill="{bg}"/>')
for j, (title, color, dash) in enumerate(
    [("Baseline frontier", ink, "2 10"), ("Frontier with ARYM", "#ac60be", "none")]
):
    y = 741 + 46 * j
    line(206, y, 274, y, color, 3.4 if j == 0 else 5, dash)
    text(295, y + 8, title, 24, ink)
svg = P.parent / "docs/images.svg"
svg.write_text("".join(s) + "</svg>")
subprocess.run(
    ["rsvg-convert", "-w", "2400", "-o", str(svg.with_suffix(".png")), str(svg)],
    check=True,
)
