"""Download only the selected test inputs and verify every file before saving."""
import argparse
from hashlib import sha256
import io
import json
from pathlib import Path
from urllib.request import urlopen
import zipfile

root = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("suite", choices=["text", "images"])
parser.add_argument("dest", type=Path)
args = parser.parse_args()


def get(url):
    with urlopen(url, timeout=120) as response:
        return response.read()


def save(name, data, expected):
    if sha256(data).hexdigest() != expected:
        raise ValueError(f"Unexpected contents: {name}")
    p = args.dest / name
    p.parent.mkdir(parents=True, exist_ok=True)
    if p.exists():
        if sha256(p.read_bytes()).hexdigest() != expected:
            raise FileExistsError(p)
    else:
        with p.open("xb") as f:
            f.write(data)
    print(p)


if args.suite == "text":
    manifest = json.loads((root / "raw/text/held-out-files.json").read_text())
    base = "https://raw.githubusercontent.com/pfalcon/canterbury-corpus/c380ef9dc1dc62691757fdfeebdc2f85710e1e46/"
    for path, item in manifest.items():
        name = path.removeprefix("publish/data/")
        if name == "enwik8":
            with zipfile.ZipFile(io.BytesIO(get("https://mattmahoney.net/dc/enwik8.zip"))) as z:
                data = z.read(name)
        elif name == "twitter.json":
            data = get("https://raw.githubusercontent.com/miloyip/nativejson-benchmark/master/data/twitter.json")
        else:
            data = get(base + name)
        save(name, data, item["sha"])
else:
    lines = (root / "raw/images/hashes.txt").read_text().splitlines()
    with zipfile.ZipFile(io.BytesIO(get("https://imagecompression.info/test_images/rgb8bit.zip"))) as z:
        for digest, name in map(str.split, lines):
            save(name, z.read(name), digest)
        for name in z.namelist():
            if name.lower() == "readme.txt" and not (args.dest / "readme.txt").exists():
                with (args.dest / "readme.txt").open("xb") as f:
                    f.write(z.read(name))
