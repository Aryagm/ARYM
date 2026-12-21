"""Draw the close-up and full compress + decompress frontier from scores.csv."""
import csv, math, subprocess
from pathlib import Path

p = Path(__file__).resolve().parent
pts = {r["method"]: (float(r["roundtrip"]), float(r["ratio"]))
       for r in csv.DictReader(open(p / "scores.csv")) if r["group"] == "all"}
ours = {"ARYM-quick": "Quick", "ARYM-fused": "Fused", "ARYM-fast": "Fast"}
base = [n for n in pts if n not in ours]


def front(names):
    best, out = 0, []
    for n in sorted(names, key=lambda n: (-pts[n][0], -pts[n][1])):
        if pts[n][1] > best:
            best = pts[n][1]
            out.append(n)
    return out[::-1]


old, new = front(base), front(pts)
assert set(ours) <= set(new)
ink, gray, purple = "#211e2d", "#555360", "#7239c3"
for wide in (False, True):
    s = ['<svg xmlns="http://www.w3.org/2000/svg" width="2600" height="1800" viewBox="0 0 1300 900"><rect width="1300" height="900" fill="#fbfaf7"/>']

    def txt(x, y, t, size=20, c=ink, b=False, a="start"):
        s.append(f'<text x="{x}" y="{y}" font-family="Arial" font-size="{size}" font-weight="{700 if b else 400}" text-anchor="{a}" fill="{c}">{t}</text>')

    def line(x, y, u, v, c="#dbd9dc", w=1, d=""):
        s.append(f'<path d="M{x} {y}L{u} {v}" fill="none" stroke="{c}" stroke-width="{w}" stroke-dasharray="{d or "none"}"/>')

    def dot(x, y, r, c, edge=1.5):
        s.append(f'<circle cx="{x}" cy="{y}" r="{r}" stroke="#fbfaf7" stroke-width="{edge}" fill="{c}"/>')

    # The full view needs a log scale because speeds span a factor of about 20.
    if wide:
        lo, hi, left, right, ticks, step = 1.95, 5.25, 3.8, 85, (5, 10, 20, 40, 80), 0.5
        X = lambda v: 107 + 1127 * math.log(v / left) / math.log(right / left)
    else:
        lo, hi, left, right, ticks, step = 4.1, 4.7, 8, 28, range(8, 29, 2), 0.1
        X = lambda v: 107 + 1127 * (v - left) / (right - left)
    Y = lambda v: 754 - 548 * (v - lo) / (hi - lo)
    xy = lambda n: (X(pts[n][0]), Y(pts[n][1]))
    txt(57, 69, "Lossless image compression", 46, ink, True)
    txt(57, 112, f"773 photos and screenshots  ·  {len(base)} competing settings with complete results", 24, gray)
    txt(1237, 66, "ARYM", 32, purple, True, "end")
    txt(107, 178, "Compression ratio ↑", 23, ink, True)
    line(590, 170, 655, 170, gray, 3, "6 7"); dot(623, 170, 6, gray); txt(669, 177, "Competitor frontier", 21, gray)
    line(938, 170, 1003, 170, purple, 4); dot(970, 170, 9, purple); txt(1017, 177, "With ARYM", 21, purple, True)
    v = math.ceil(lo / step - 1e-9) * step
    while v <= hi + 1e-9:
        line(107, Y(v), 1234, Y(v))
        txt(92, Y(v) + 7, f"{v:.1f}×", 19, gray, False, "end")
        v += step
    for i in ticks:
        line(X(i), 754, X(i), 761, gray)
        txt(X(i), 788, str(i), 20, gray, False, "middle")
    line(107, 754, 1234, 754, gray, 1.5)
    txt(670, 838, "Compress + decompress speed (megapixels/s" + (", log scale" if wide else "") + ") →", 24, ink, True, "middle")
    txt(670, 876, ("" if wide else "Close-up. ") + "Apple M4 Max, up to 3 workers. Startup and file I/O included.", 18, gray, False, "middle")
    s.append('<clipPath id="area"><rect x="105" y="202" width="1130" height="552"/></clipPath><g clip-path="url(#area)">')
    path = lambda ns: " ".join("%f,%f" % xy(n) for n in ns)
    seg = lambda q: q[q.index("JXL013-e4"): q.index("JXL013-e2") + 1]
    s.append(f'<polygon points="{path(seg(new) + seg(old)[::-1])}" fill="#d7bafa"/>')
    for n in base:
        if n not in old:
            dot(*xy(n), 5.5, "#b5b2bf")
    s.append(f'<polyline points="{path(old)}" stroke="{gray}" stroke-width="3" stroke-dasharray="6 7" fill="none"/>')
    s.append(f'<polyline points="{path(seg(new))}" stroke="{purple}" stroke-width="4.5" stroke-linejoin="round" fill="none"/>')
    for n in old:
        dot(*xy(n), 6, gray)
    for n in ours:
        dot(*xy(n), 11 if not wide else 9, purple, 2.5)
    s.append("</g>")

    def lab(n, t, dx, dy, a="middle"):
        x, y = xy(n)
        txt(x + dx, y + dy, t, 19, gray, False, a)

    J = "JPEG XL e"
    if wide:
        for n, t, dx, dy, a in [("JXL013-e7", J + "7", 12, -14, "start"), ("JXL013-e5", J + "5", 10, -14, "start"),
                                ("JXL013-e4", J + "4", -8, 32, "end"), ("JXL013-e2", J + "2", 12, -14, "start"),
                                ("flz_med_zstd1", "Filter + Zstd", 0, -18, "middle"), ("zpng", "Zpng", 0, -18, "middle"),
                                ("qoi", "QOI", -14, 6, "end"), ("JXL013-e1", J + "1", -14, 14, "end"),
                                ("FFV1", "FFV1", 0, 30, "middle"), ("fpnge", "FPNGE", -14, 6, "end"),
                                ("HTJ2K", "HTJ2K", 0, 30, "middle"), ("PNG10", "PNG", 0, 30, "middle")]:
            if n in pts:
                lab(n, t, dx, dy, a)
        x, y = xy("ARYM-fused")
        txt(x, y - 44, "ARYM", 21, purple, True, "middle")
    else:
        lab("JXL013-e4", J + "4", -14, 30, "end")
        lab("JXL013-e3", J + "3", -14, 30, "end")
        lab("JXL013-e2", J + "2", 8, -20, "start")
        lab("charls_jpegls_hp1", "JPEG-LS", -14, 30, "end")
        for n, dx, dy in [("ARYM-quick", 45, -78), ("ARYM-fused", 75, -78), ("ARYM-fast", 20, 62)]:
            x, y = xy(n)
            u, v = x + dx, y + dy
            line(x, y, u, v + (36 if dy < 0 else -24), purple, 1.8)
            dot(x, y, 11, purple, 2.5)
            txt(u, v, "ARYM " + ours[n], 24, purple, True, "middle")
            txt(u, v + 26, "%.3f×  ·  %.1f MP/s" % (pts[n][1], pts[n][0]), 19, purple, False, "middle")
    s.append("</svg>")
    name = "ARYM-image-pareto" + ("-full" if wide else "") + ".png"
    subprocess.run(["rsvg-convert", "-o", str(p / name)], input="".join(s).encode(), check=True)
print(len(base), "competitors;", "frontier:", new)
