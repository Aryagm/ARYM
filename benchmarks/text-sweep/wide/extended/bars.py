"""ARYM Adaptive against the smallest external archive at equal or higher
round-trip speed, for each collection. Writes margins.csv and ARYM-collections.png.
Collections in `new` were downloaded after the settings were frozen (pgtest/freeze.json).
NLTK Gutenberg was too, but it includes books used in development, so it is not in `new`."""
import csv, subprocess
from html import escape
from pathlib import Path
p = Path(__file__).resolve().parent
names = {'inaugural': 'Inaugural addresses', 'state_union': 'State of the Union', 'gutenberg': 'NLTK Gutenberg',
         'webtext': 'NLTK WebText', 'WMT13 combined': 'WMT13', 'Cornell': 'Cornell reviews', 'WikiText-2 Raw': 'WikiText-2'}
rival = {'Kanzi7': 'Kanzi 7', 'Kanzi7auto': 'Kanzi 7 auto', 'PPMd5': 'PPMd 5', '7zPPMd12': '7-Zip PPMd 12', 'BSC2p': 'BSC 2p', 'BSC2': 'BSC 2'}
new = {'Reuters', 'state_union', 'inaugural', 'WikiText-2 Raw', 'Cornell', 'WMT13 combined', 'webtext', 'Brown'}
ours = ('Layout', 'Speed', 'Repeat')
def margin(ms, size):
    a = ms['Layout2']
    ext = [m for n, m in ms.items() if not n.startswith(ours)]
    r = min((m for m in ext if float(m['speed']) >= float(a['speed'])), key=lambda m: int(m[size]))
    return 100*(1 - int(a[size])/int(r[size])), r['method'], len(ext), a, r
groups = {}
for r in csv.DictReader(open(p/'scores.csv')):
    groups.setdefault(r['group'], {})[r['method']] = r
rows = []
for g, ms in groups.items():
    v, n, k, a, r = margin(ms, 'bytes')
    assert (v > 0) == (not a['external_dominators'])
    rows.append((v, names.get(g, g), n, k, a['bytes'], r['bytes'], a['speed'], r['speed'], g in new))
pg = {r['method']: r for r in csv.DictReader(open(p/'../../pgtest/summary.csv')) if r['group'] == 'all'}
v, n, k, a, r = margin(pg, 'archive')
rows.append((v, 'PG-19 books', n, k, a['archive'], r['archive'], a['speed'], r['speed'], True))
rows.sort(key=lambda x: (not x[8], -x[0]))
fresh, used = [x for x in rows if x[8]], [x for x in rows if not x[8]]
with open(p/'margins.csv', 'w') as f:
    w = csv.writer(f, lineterminator='\n')
    w.writerow(['collection', 'pct_smaller', 'rival', 'external_settings', 'adaptive_bytes', 'rival_bytes', 'adaptive_MBps', 'rival_MBps', 'new_after_freeze'])
    w.writerows((x[1], x[0], *x[2:]) for x in rows)
assert len(fresh) == 9 and all(x[0] > 0 for x in fresh)
assert len(used) == 7 and sum(x[0] > 0 for x in used) == 5
ink, gray, purple, red = '#211e2d', '#555360', '#7239c3', '#c2491d'
H = 1190
s = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1300 {H}"><rect width="1300" height="{H}" fill="#fbfaf7"/>']
def txt(x, y, t, z=24, c=ink, b=0, a='start'):
    s.append(f'<text x="{x}" y="{y}" font-family="Arial" font-size="{z}" font-weight="{700 if b else 400}" text-anchor="{a}" fill="{c}">{escape(t)}</text>')
def line(x, y, u, v, c, w=1):
    s.append(f'<path d="M{x} {y}L{u} {v}" stroke="{c}" stroke-width="{w}"/>')
txt(57, 82, f'Ahead on all {len(fresh)} collections it wasn’t tuned on', 48, ink, 1)
txt(57, 130, 'ARYM Adaptive’s file size vs the smallest rival that ran at least as fast', 28, gray)
txt(1243, 80, 'ARYM', 32, purple, 1, 'end')
z, scale = 520, 108
txt(z - 16, 197, 'Larger', 22, red, 1, 'end'); txt(z + 16, 197, 'Smaller', 22, purple, 1)
txt(1243, 197, 'Best rival', 22, gray, 1, 'end')
def row(y, x):
    v, name, n = x[:3]
    c = purple if v > 0 else red
    txt(57, y + 9, name, 26)
    e = z + scale*v
    s.append(f'<rect x="{min(z, e)}" y="{y-14}" width="{abs(e-z)}" height="28" fill="{c}"/>')
    txt(e + (12 if v > 0 else -12), y + 9, f'{abs(v):.1f}%' if abs(v) >= .1 else f'{abs(v):.2f}%', 26, c, 1, 'start' if v > 0 else 'end')
    txt(1243, y + 8, rival[n], 23, gray, 0, 'end')
def block(top, title, xs):
    txt(57, top, title, 24, ink, 1)
    for i, x in enumerate(xs):
        y = top + 45 + 50*i
        if i: line(57, y - 25, 1243, y - 25, '#e6e3e6')
        row(y, x)
    line(z, top + 20, z, top + 20 + 50*len(xs), '#8d8896', 1.5)
    return top + 20 + 50*len(xs)
end = block(250, 'New data, downloaded after settings were locked', fresh)
line(57, end + 18, 1243, end + 18, '#8d8896', 1.5)
block(end + 62, 'Used at least partly during development', used)
s.append('</svg>')
subprocess.run(['rsvg-convert', '-w', '2600', '-o', str(p/'ARYM-collections.png')], input=''.join(s).encode(), check=True)
