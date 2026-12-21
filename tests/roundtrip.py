"""Small correctness tests. No downloads, corpus or timing required."""
import random
import subprocess
import sys
import tempfile
from pathlib import Path

build = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    source, packed, decoded = (Path(tmp) / x for x in ("source", "packed", "decoded"))

    def check(exe, mode, data):
        source.write_bytes(data)
        packed.unlink(missing_ok=True)
        decoded.unlink(missing_ok=True)
        subprocess.run([build / exe, mode, source, packed], check=True, timeout=45)
        subprocess.run([build / exe, "d", packed, decoded], check=True, timeout=45)
        if decoded.read_bytes() != data:
            raise ValueError(f"Round trip failed for {exe} {mode}")

    for raw in [b"", b"x", bytes(range(256))*16, random.Random(42).randbytes(650001)]:
        check("arym", "dense", raw)
    # Cross both parallel thresholds and trigger reversible text transforms.
    text = b"One two three four five six seven eight nine ten.\r\n" * 51000
    for mode in ("dense", "shared", "turbo"):
        check("arym", mode, text)
    packed.write_bytes(packed.read_bytes()[:-1])
    if not subprocess.run([build / "arym", "d", packed, decoded], timeout=10).returncode:
        raise ValueError("Accepted a truncated archive")
    for mode in sys.argv[2:]:
        for w, h in [(1, 1), (31, 19), (7, 1031)]:
            rgb = random.Random(28).randbytes(w*h*3)
            check("arym-" + mode, "c", f"P6\n{w} {h}\n255\n".encode() + rgb)
