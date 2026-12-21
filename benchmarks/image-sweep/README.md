# Lossless image sweep

[Close-up](ARYM-image-pareto.png) · [Full chart](ARYM-image-pareto-full.png) · [Interactive chart](frontier.html) · [Scores](scores.csv)

This compares three frozen ARYM builds with 23 other settings on 773 images. The codecs and settings were locked before any of these images were measured. All 40,193 completed round trips restored the input exactly.

## Images

| Collection | Images | Source |
| --- | ---: | --- |
| CLIC 2020 Professional validation | 41 | data.vision.ee.ethz.ch/cvl/clic |
| Tecnick photos | 100 | qoiformat.org/benchmark |
| Game screenshots | 618 | qoiformat.org/benchmark |
| Web screenshots | 14 | qoiformat.org/benchmark |

Every image was converted to 8-bit RGB PPM at its original size. Transparency and metadata were removed. The images are not included here. [inputs.jsonl](inputs.jsonl) lists the source and SHA-256 of each one.

Sixteen of the 773 images were used in a [pilot](pilot) after the freeze. Leaving them out does not change which ARYM builds reach the frontier. See the `new` group in [scores.csv](scores.csv).

## Timing

- Apple M4 Max on AC power, up to three workers per codec, one codec at a time.
- Times include program startup and file I/O. Hash checks happen outside the timer.
- The first pass ran all 26 settings. Two more passes ran 13 of them: all ARYM builds and every setting on the encoding or combined-speed frontier after the first pass. Scores are medians, so the other settings have one timing.
- Image and codec order were shuffled within each collection.
- Combined speed divides total megapixels by total encoding plus decoding time. Ratio is three bytes per pixel divided by total archive bytes.
- The machine was in light use. [conditions.log](conditions.log) records power and load every 30 seconds after the run was paused and resumed.

## Changes during the run

- The locked [protocol](pilot/PROTOCOL.md) made encoding speed the main measure. During the first pass we moved the headline to combined speed, to match the text benchmark. ARYM reaches both frontiers, and both are reported.
- At the same time we added combined-speed frontier settings to the repeat passes. This only added settings.

## Limits

- Results come from one computer and may differ on others. FPNG and FPNGE are written for x86, so their ARM timings understate them.
- WebP cannot store the 20,667-pixel-tall image `screenshot_web10`. The `all` group leaves WebP out. The `common` group compares all 26 settings on the other 772 images.
- The settings named `flz` are our own simple filters followed by Zstandard or LZ4. They are baselines, not published codecs.
- Neural, GPU and closed-source codecs were not tested here.

## Files

| Path | Contents |
| --- | --- |
| `frozen/` | Source of ARYM Quick, Fused and Fast. Two include paths changed so they build here. `fast/raster.h` was missing from the original source snapshot and was added. |
| `pass1.csv` to `pass3.csv` | Every timing, archive size, peak memory and hash |
| `scores.csv`, `timings.csv` | Results by collection, and by pass |
| `pilot/lock.json` | Exact commands and executable hashes |
| `wrappers/` | Source and pinned versions for the smaller competing codecs |
| `errors.log` | The three WebP failures |

## Rebuild the results

Python 3 is enough for the scores. The charts also need `rsvg-convert`.

```sh
cd benchmarks/image-sweep
python3 score.py
python3 graph.py
python3 pareto.py
```

`fetch.py`, `run.py`, `resume.sh` and `finish.sh` are the original scripts. They expect the original folder layout and are kept as a record.
