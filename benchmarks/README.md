# Benchmark record

The current results live in [text-sweep](text-sweep) and [image-sweep](image-sweep). The rest of this page covers earlier experiments.

## Verify before interpreting

Run from the repository root with Python 3.9+.

```sh
python3 benchmarks/audit.py
```

This checks the [SHA-256 inventory](SHA256SUMS) of archived files, verifies the split by input hash, checks verification flags and unique trial IDs, and rebuilds all 13 text and 19 image results and frontier memberships from the recorded rows. The manifest protects the published snapshot against changes. It was generated at release time and cannot independently authenticate events on the original machine.

| Location | Contents |
| --- | --- |
| [raw/text](raw/text) | The 1,073-row single-file log, initial snapshot, command and input manifests, and separate batch and tuning records |
| [raw/images-rerun](raw/images-rerun) | Release build, 45 complete passes with a verified decode on each image |
| [raw/images](raw/images) | 14-image RGB8 per-file results, repeated timings and original binary and source checksums |
| [raw/kodak](raw/kodak) | 24-image Kodak development runs |
| [raw/development](raw/development) | Earlier experiments, including unsuccessful variants and parameter sweeps |
| [derived](derived) | Tables computed from measured results, including the label changes from Refine to ARYM |
| [reference](reference) | Historical measurement scripts, compiler commands and baseline wrappers with their original workspace paths. These document the experiments and depend on the former directory layout. Use the commands below for fresh runs. |

The raw files are byte-for-byte copies of retained records, including original names, line endings and precision. Some are summaries because those experiments saved only aggregates. The initial snapshot overlaps the completed run. Do not concatenate them. The separate [environment record](environment-sanitized.txt) omits the battery identifier, username and installation paths. No original corpora, executables or personal environment dumps are shipped.

## Text protocol

The development binary was called `refine`. Its SHA-256 is in the environment record. The public build reorganizes sources and uses CMake. Recompilation can change executable hashes, timings and archive compatibility.

Each file was a separate invocation. The timer included process launch and I/O, with no forced disk sync or cache flush. The original script compared the SHA-256 of the recovered bytes with the input outside the timer. Round 0 counts. ARYM, Zstd 3, Zstd 3 with four workers, LZ4, PPMd and gzip have three rounds. Other settings have one. The interrupted ZPAQ enwik8 attempt was restarted separately and only its completed observation is present. The batch series has its own warm-up and is excluded.

The 23 development files include Shakespeare and Calgary. Two Canterbury files were exact duplicates and were excluded by SHA-256. The scored groups are the remaining nine Canterbury files, Bible text, Twitter JSON and enwik8. Excluding exact files does not preclude related passages. The groups have very different sizes and redundancy. In particular the small JSON file has the same group weight as the 100 MB Wikipedia extract.

1. Sum bytes and times across files within each group and round.
2. Divide group input bytes by archive bytes for the ratio. Throughput is input MB divided by the sum of median encoding seconds and median decoding seconds.
3. Take the geometric mean of each metric across the four groups.
4. Keep a point if no other setting matches or beats both values while improving at least one.

The programs were run sequentially. Shared and Turbo use up to four workers, Dense is serial in the comparison, and Zstd3-T4 requests four workers. Other baselines use serial defaults or one worker. PPMd is order 6 with a 128 MiB model. The ZPAQ wrapper uses libzpaq method 5 with no x86 JIT on ARM. See [exact commands](raw/text/commands.json). The speed comparisons describe these builds and settings only.

## Try a fresh run

Build from the root README first. The following commands download external test files, check the recorded SHA-256 values and write to new paths. Choose a new output filename each time. The runner refuses to overwrite previous measurements.

```sh
python3 benchmarks/fetch.py text data/text
python3 benchmarks/run.py text data/text runs/text.csv
python3 benchmarks/fetch.py images data/images
python3 benchmarks/run.py images data/images runs/images.csv --modes rans jxl3
```

The new runner defaults to three rounds and verifies every decode. It runs ARYM for text and supports the image programs plus JPEG XL efforts 1–7 using installed cjxl and djxl. To compare the original ten text baselines, consult the archived wrappers and commands. The offline audit requires none of those programs.

Sources are the [pinned Canterbury mirror](https://github.com/pfalcon/canterbury-corpus/tree/c380ef9dc1dc62691757fdfeebdc2f85710e1e46), [enwik8](https://mattmahoney.net/dc/textdata.html), [nativejson-benchmark](https://github.com/miloyip/nativejson-benchmark) and [Image Compression Benchmark RGB8](https://imagecompression.info/test_images/). Keep the image dataset's readme with the downloaded images. Respect each source's terms.

## Original image measurements

The 14-image test set contains 156,870,488 pixels and was reused across rounds. Kodak was used in development. The file-based test verified complete decoded PPM hashes. Timed encode repeats checked archive lengths. Reported MP/s divides total megapixels by median whole-set encoding seconds. Compression ratio uses three bytes per pixel and complete archives.

The chart comparison requested three workers for JPEG XL and used three channel workers for ARYM rANS (`quad` in the logs), Lift, Color and Blend. Stripes and the higher-thread JPEG XL runs are separate. Rapid's source changed after the timed binary was frozen. Its current source should not be treated as that exact build. Gaming activity may have affected timings. The rerun below is separate from this record.

## Image rerun

The [rerun](raw/images-rerun) used commit `ffaff9f4ec85ae966806cbb9010abec26401356d` in Release mode on an M4 Max on AC power after the gaming workload stopped. The same 14 images were reused. This is a timing replication on a known benchmark. [Environment and executable hashes](raw/images-rerun/environment.txt) record libjxl 0.11.1, libwebp 1.6.0 and ImageMagick 7.1.2-12. The [runner](reference/sprint.py) checks the SHA-256 of each input and each decoded PPM, including its header. Files ran one at a time with startup and I/O timed and hashing excluded.

The first pass has no suffix. Passes two and three use `-2` and `-3`. The [run order](reference/images/run.sh) varies across passes. All eight ARYM modes, JPEG XL efforts 1–3 with three workers and efforts 2–3 with 18 requested threads have three passes. JPEG XL efforts 4–7, WebP m1 multithreaded and single-thread PNG24 quality 95 have one each. No observations were discarded. Divide 156.870488 megapixels by the median complete-pass wall time for each direction. Ratio uses 470,611,464 raw RGB bytes divided by total archive bytes. Files were compressed separately.

The [summary](derived/images/summary.csv) scores the full field and a separate three-worker comparison. The latter includes Color, Blend, Lift, Fast, Rapid, rANS (named quad in raw logs) and JPEG XL e1–e7. Stripes and Bands can use up to 18 tasks. A setting is on the frontier if no other tested setting matches or improves both encoding speed and ratio while strictly improving one. Small differences may be timing noise. The [chart](../docs/images.png) shows all seven three-worker baselines and the three ARYM points that extend their frontier.

To repeat all 45 passes on macOS after the release build, with the external codecs installed, run from the repository root in a fresh output directory.

```sh
set -e
python3 benchmarks/fetch.py images data/images
mkdir -p runs
work=$(mktemp -d runs/image-suite.XXXXXX)
mkdir "$work/results"
cp benchmarks/reference/images/inputs.sha256 "$work/"
cp benchmarks/reference/sprint.py benchmarks/reference/images/run.sh benchmarks/raw/images-rerun/hashes.txt "$work/results/"
for f in data/images/*.ppm; do ln -s "$PWD/$f" "$work/results/"; done
for m in fast color blend stripe bands rapid lift; do cp "build/arym-$m" "$work/results/$m"; done
cp build/arym-rans "$work/results/quad"
(cd "$work/results" && sh run.sh > timings.log)
```

To regenerate the published figures from the audited tables, install `rsvg-convert` and run `python3 benchmarks/text_frontier.py` and `python3 benchmarks/image_frontier.py`. Font rendering may vary.
