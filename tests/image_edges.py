# Round trips on synthetic images, damaged archives and invalid headers.
import random, subprocess, sys
import tempfile
from pathlib import Path

build = Path(sys.argv[1])
for mode in ["fast", "rans", "stripe", "rapid"]:
    exe = build / ("arym-" + mode)
    with tempfile.TemporaryDirectory() as S:
        rng = random.Random(3)
        p, a, b = [Path(S) / n for n in ["t.ppm", "t.arc", "t.out"]]
        count = 0
        shapes = [
            (1, 1),
            (1, 257),
            (257, 1),
            (2, 2),
            (7, 9),
            (120, 117),
            (512, 512),
            (33, 200),
            (3, 64),
            (65536, 1),
            (1, 65536),
            (1000, 63),
            (1000, 64),
            (999, 129),
        ]
        for w, h in shapes if mode == "rapid" else shapes[:7] + [(7, 1031)]:
            for kind in range(6 if mode == "rapid" else 4):
                if kind == 0:
                    raw = bytes(3 * w * h)
                elif kind == 1:
                    raw = bytes([255]) * (3 * w * h)
                elif kind == 2:
                    raw = bytes([255, 0, 127]) * (w * h)
                elif kind == 3:
                    raw = rng.randbytes(3 * w * h)
                elif kind == 4:
                    raw = bytes(rng.choice([0, 255]) for _ in range(3 * w * h))
                else:
                    raw = bytes(
                        (x * 7 + y * 3 + (rng.random() < 0.1) * rng.randrange(256))
                        & 255
                        for y in range(h)
                        for x in range(3 * w)
                    )
                p.write_bytes(f"P6\n{w} {h}\n255\n".encode() + raw)
                a.unlink(missing_ok=True)
                b.unlink(missing_ok=True)
                subprocess.run([exe, "c", p, a], check=True)
                subprocess.run([exe, "d", a, b], check=True)
                assert p.read_bytes() == b.read_bytes(), (w, h, kind)
                count += 1
        if mode != "rapid":
            # Use a long random archive for the deterministic payload damage cases.
            p.write_bytes(b"P6\n512 512\n255\n" + rng.randbytes(3 * 512 * 512))
            subprocess.run([exe, "c", p, a], check=True)
        good = a.read_bytes()
        bad = 0
        for i, corrupted in enumerate(
            [
                good[:-1],
                good + b"X",
                good[:100] + b"123" + good[103:],
                good[:20],
                good[:5000] + bytes([good[5000] ^ 1]) + good[5001:],
                good[: len(good) // 2],
            ]
        ):
            a.write_bytes(corrupted)
            r = subprocess.run([exe, "d", a, b], capture_output=True)
            assert r.returncode == 1, (i, r)
            bad += 1
        if mode != "rapid":
            print(
                f"{mode}: {count} round trips passed, {bad} damaged archives rejected"
            )
            continue
        # random corruption fuzz: must not crash (exit 1 or exit 0 w/ checksum ok)
        for t in range(200):
            c = bytearray(good)
            for _ in range(rng.randrange(1, 4)):
                c[rng.randrange(len(c))] ^= 1 << rng.randrange(8)
            a.write_bytes(c)
            b.unlink(missing_ok=True)
            r = subprocess.run([exe, "d", a, b], capture_output=True)
            assert r.returncode in (0, 1), (t, r.returncode, r.stderr)
            if r.returncode == 0:
                assert b.read_bytes() == p.read_bytes()
        for hdr in [
            b"P6\n2 2\n255 \n",
            b"P6 2 2 255\n",
            b"P6\n02 2\n255\n",
            b"P5\n2 2\n255\n",
            b"P6\n2 2\n65535\n",
        ]:
            p.write_bytes(hdr + bytes(12))
            assert (
                subprocess.run([exe, "c", p, a], capture_output=True).returncode == 1
            ), hdr
        print(f"{mode}: {count} round trips passed, {bad} damaged archives rejected")
