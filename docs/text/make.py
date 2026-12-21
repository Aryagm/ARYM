"""Draw the text explainers. Usage: python3 make.py shakespeare.txt path/to/arym-text

Uses Project Gutenberg's complete Shakespeare (5,638,481 bytes) and rsvg-convert.
"""
from pathlib import Path
from collections import Counter
from html import escape
from math import log2
import re, subprocess, sys, tempfile

out = Path(__file__).resolve().parent
paper, ink, gray, soft = '#fbfaf7', '#211e2d', '#555360', '#e6e2e6'
purple, light = '#7239c3', '#e6d8f8'
s = []

def start(title, sub):
    s[:] = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1300 900">']
    rect(0, 0, 1300, 900, paper)
    txt(57, 82, title, 50, ink, 1)
    txt(57, 132, sub, 28, gray)
    txt(1243, 80, 'ARYM', 32, purple, 1, 'end')

def rect(x, y, w, h, c, r=0):
    s.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{c}"/>')

def txt(x, y, t, z=28, c=ink, b=0, a='start', font='Arial'):
    s.append(f'<text x="{x}" y="{y}" font-family="{font}" font-size="{z}" fill="{c}" '
             f'font-weight="{700 if b else 400}" text-anchor="{a}" xml:space="preserve">{escape(str(t))}</text>')

def save(name):
    subprocess.run(['rsvg-convert', '-w', '2600', '-o', str(out / name)],
                   input=(''.join(s) + '</svg>').encode(), check=True)

def digits(n):
    return subprocess.run([sys.executable, '-X', 'int_max_str_digits=0', '-c',
        'import sys;print(int.from_bytes(sys.stdin.buffer.read(),"big"))'],
        input=n, capture_output=True, check=True).stdout.decode().strip()

book, codec = Path(sys.argv[1]), Path(sys.argv[2]).resolve()
data = book.read_bytes()

# 1. Shakespeare in three numbers. A leading 1 byte keeps leading zeros and a
# trailing 1 digit keeps each fraction finite and exact.
sys.set_int_max_str_digits(0)
with tempfile.TemporaryDirectory() as tmp:
    arc, back = Path(tmp) / 'a', Path(tmp) / 'b'
    subprocess.run([codec, 'phase4', book, arc], check=True)
    a = arc.read_bytes()
    k = (len(a) + 2) // 3
    nums = ['0.' + digits(b'\1' + a[i*k:(i+1)*k]) + '1' for i in range(3)]
    joined = b''
    for v in nums:
        n = int(v[2:-1])
        joined += n.to_bytes((n.bit_length() + 7) // 8, 'big')[1:]
    assert joined == a
    arc.write_bytes(joined)
    subprocess.run([codec, 'd', arc, back], check=True)
    assert back.read_bytes() == data
sizes = [len(data), len('\n'.join(nums)) + 1, len(a)]
print('places', [len(v) - 2 for v in nums], 'sizes', sizes, 'decimal/binary', sizes[1] / sizes[2])
start('All of Shakespeare in three numbers', 'Each one runs for more than a million decimal places')
for i, v in enumerate(nums):
    txt(57, 245 + i*88, v[:29] + '…', 60, purple, 1, 'start', 'Menlo')
rect(57, 487, 1186, 1.5, '#cfcbd2')
for i, (t, n, c) in enumerate(zip(('Original text', 'As three decimals', 'As binary'), sizes, (gray, '#a98ad6', purple))):
    y = 575 + i*108
    txt(57, y, t, 32, ink, 1)
    rect(365, y - 38, 670*n/sizes[0], 54, c, 5)
    txt(1243, y, f'{n/1e6:.2f} MB', 34, ink, 1, 'end')
save('1-numbers.png')

# 2. Letter frequencies.
c = Counter(data[m.start() + 3] for m in re.finditer(rb' th', data))
n = sum(c.values())
start('What comes after a space and “th”?', 'The five most common next letters in Shakespeare')
for x, t, al in ((57, 'Letter', 'start'), (215, 'How often', 'start'), (1243, 'Ideal cost', 'end')):
    txt(x, 222, t, 27, gray, 1, al)
for i, (ch, v) in enumerate(c.most_common(5)):
    y, p = 312 + i*123, v/n
    print(chr(ch), p, -log2(p))
    txt(70, y, chr(ch), 62, ink, 1)
    rect(215, y - 47, 1150*p, 58, light if i else purple, 5)
    txt(236 + 1150*p, y - 5, f'{p:.1%}', 36, ink, 1)
    txt(1243, y - 5, f'{-log2(p):.2f} bits', 36, purple, 1, 'end')
save('2-letters.png')

# 3. Arithmetic decoding.
start('How 0.625 spells “ABA”', 'A gets the first 75%, B gets the rest. Zoom in wherever 0.625 lands')
fmt = lambda v: f'{v:.6f}'.rstrip('0').rstrip('.') or '0'
lo, hi = 0.0, 1.0
for i, ch in enumerate('ABA'):
    x, y, w, mid = 190, 265 + i*215, 1010, lo + (hi - lo)*.75
    txt(57, y + 62, ch, 66, purple, 1)
    for t, f, g in (('A', 0, .75), ('B', .75, .25)):
        on = t == ch
        rect(x + w*f, y, w*g - 4, 88, purple if on else soft, 6)
        txt(x + w*(f + g/2), y + 59, t, 44, 'white' if on else gray, 1, 'middle')
    for v, q, al in ((lo, 0, 'start'), (mid, .75, 'middle'), (hi, 1, 'end')):
        txt(x + w*q, y + 124, fmt(v), 26, gray, 0, al)
    p = x + w*(.625 - lo)/(hi - lo)
    rect(p - 2, y, 4, 88, '#ffe9a8')
    s.append(f'<path d="M{p-13} {y-21}h26l-13 18Z" fill="{ink}"/>')
    txt(p, y - 30, '0.625', 28, ink, 1, 'middle')
    lo, hi = (lo, mid) if ch == 'A' else (mid, hi)
save('3-range.png')

# 4. Reversible rewriting, on a famous line.
start('Make the text easier to compress', 'Every step can be undone exactly. Simplified example')
Z, W = 35, 35*.60205
def tokens(x, y, parts):
    # kind 0 is plain text, 1 a word code, 2 a marker
    for kind, t in parts:
        w = len(t)*W
        if kind:
            rect(x - 4, y - 34, w + 8, 46, purple if kind == 1 else light, 6)
        txt(x, y, t, Z, 'white' if kind == 1 else purple if kind == 2 else ink, kind > 0, 'start', 'Menlo')
        x += w + (12 if kind == 2 else W)
steps = [
    ('Start with the original', [[(0, 'It is a truth universally acknowledged,'), (2, '↵')],
                                 [(0, 'that a single man in possession of a good fortune…')]]),
    ('Store line breaks separately', [[(0, 'It is a truth universally acknowledged, that a…')]]),
    ('Turn capitals into markers', [[(2, '↑'), (0, 'it is a truth universally acknowledged, that a…')]]),
    ('Swap common words for short codes', [[(2, '↑'), (0, 'it'), (1, '1'), (0, 'a truth universally acknowledged,'), (1, '2'), (0, 'a')],
                                           [(0, 'single man'), (1, '3'), (0, 'possession'), (1, '4'), (0, 'a good fortune…')]]),
]
y = 212
for i, (t, lines) in enumerate(steps):
    if i:
        rect(57, y - 42, 1186, 1.5, '#dbd9dc')
    txt(57, y + 8, t, 29, purple, 1)
    for j, parts in enumerate(lines):
        tokens(62, y + 66 + 56*j, parts)
    y += 138 + 56*(len(lines) - 1)
save('4-rewrite.png')

# 5. Real block-sorting rows: every place "he " occurs, ordered by what follows.
key = b'he '
pos = sorted((m.start() for m in re.finditer(re.escape(key), data)), key=lambda p: data[p:p + 300])
prev = Counter(chr(data[p - 1]) for p in pos)
t = (prev['t'] + prev['T'])/len(pos)
print('before "he ":', len(pos), prev.most_common(5), t)
i0 = next(i for i, p in enumerate(pos) if data[p:].startswith(b'he king and '))
start('Sort the book by what comes next', 'Similar text lines up, so the letters before it become easy to guess')
txt(57, 218, 'Letter before', 27, purple, 1)
txt(300, 218, 'Text it was sorted by', 27, gray, 1)
for i, p in enumerate(pos[i0:i0 + 7]):
    y = 290 + i*62
    b = chr(data[p - 1])
    rect(105, y - 40, 54, 54, purple if b in 'tT' else light, 6)
    txt(132, y, b, 36, 'white' if b in 'tT' else purple, 1, 'middle', 'Menlo')
    row = re.sub(r'\s+', ' ', data[p:p + 60].decode('utf8', 'ignore'))[:42]
    txt(300, y, row + '…', 34, ink, 0, 'start', 'Menlo')
rect(57, 716, 1186, 1.5, '#cfcbd2')
txt(57, 800, f'{t:.0%}', 74, purple, 1)
txt(240, 772, f'of the {len(pos):,} times “he ” appears in Shakespeare,', 32, ink)
txt(240, 816, 'the letter before it is “t” or “T”', 32, ink)
save('5-sorting.png')
