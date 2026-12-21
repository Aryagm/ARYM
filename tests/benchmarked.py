"""Round-trip the benchmarked codecs on edge cases and reject damaged archives."""
import random
import subprocess
import sys
import tempfile
from pathlib import Path

build = Path(sys.argv[1]).resolve()
rng = random.Random(773)


def ppm(w, h, pixels):
    return b"P6\n%d %d\n255\n" % (w, h) + bytes(pixels)


def tiles(w, h, colors):
    palette = [rng.randbytes(3) for _ in range(colors)]
    return ppm(w, h, b"".join(palette[(x // 8 * 7 + y // 8 * 3) % colors] for y in range(h) for x in range(w)))


gradient = b"".join(bytes(((x + y) & 255, (2 * x + y) & 255, (x * y >> 6) & 255)) for y in range(200) for x in range(300))
images = [ppm(1, 1, b"abc"), ppm(255, 1, rng.randbytes(765)), ppm(1, 97, rng.randbytes(291)),
          ppm(64, 33, rng.randbytes(64 * 33 * 3)), ppm(300, 200, gradient), ppm(17, 5, bytes(255)),
          tiles(320, 240, 12), tiles(320, 240, 700)]
words = ["the", "whale", "and", "Ishmael", "sea", "captain", "of", "voyage", "ship", "morning"]
prose = " ".join(rng.choice(words) for _ in range(900000)).encode()
texts = [b"", b"x", bytes(range(256)) * 16, rng.randbytes(30000), prose[:20000], prose[:700000], prose]
jobs = [(f"arym-image-{m}", "c", images) for m in ("quick", "fused", "fast")]
jobs += [("arym-text", m, texts) for m in ("phase4", "phase4-fast")]

with tempfile.TemporaryDirectory() as tmp:
    source, packed, decoded = (Path(tmp) / x for x in ("source", "packed", "decoded"))
    for exe, mode, inputs in jobs:
        for data in inputs:
            source.write_bytes(data)
            packed.unlink(missing_ok=True)
            decoded.unlink(missing_ok=True)
            subprocess.run([build / exe, mode, source, packed], check=True, timeout=60)
            subprocess.run([build / exe, "d", packed, decoded], check=True, timeout=60)
            if decoded.read_bytes() != data:
                raise ValueError(f"Round trip failed for {exe} {mode}, {len(data)} bytes")
        packed.write_bytes(packed.read_bytes()[:-1])
        if not subprocess.run([build / exe, "d", packed, decoded], stderr=subprocess.DEVNULL, timeout=60).returncode:
            raise ValueError(f"{exe} accepted a truncated archive")
print("ok")
