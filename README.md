# ARYM

Experimental lossless compression for text-heavy files and RGB images, by Arya Manjaramkar.

ARYM explores how much compression you give up when you split a file across cores. Dense keeps one evolving model. Shared gives each worker a copy of the same partially trained model. Turbo lets workers start independently.

[Text results](#text-results) · [Image results](#images) · [Diagrams](docs/README.md) · [Build and try it](#quick-start) · [Inspect the logs](benchmarks/raw) · [Reproduce the analysis](benchmarks/README.md) · [Source](src)

## Quick start

Use recent Clang and Clang++, CMake 3.18+, zlib development headers and Python 3.9+ for the tests. The development machine is an Apple M4 Max running macOS with Apple Clang 17. The code uses POSIX APIs and Clang vector intrinsics.

```sh
git clone https://github.com/Aryagm/ARYM.git
cd ARYM
CC=clang CXX=clang++ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

build/arym turbo README.md build/demo.arym
build/arym d build/demo.arym build/restored.md
cmp README.md build/restored.md
```

The original machine used the macOS 26.5 SDK. If the default SDK fails to link, pass `-DCMAKE_OSX_SYSROOT=/path/to/MacOSX26.5.sdk` to the CMake configuration step with the path to your installed SDK.

Choose `dense`, `shared` or `turbo` to encode. The decoder reads the mode from the archive. Small files can fall back to one stream. To see parallel operation, try a book larger than 3 MB.

**Research software.** Use trusted inputs, fresh destination paths and a backup. Outputs can overwrite files. The formats are experimental, and compatibility across builds is untested. The text CLI reads the entire input into memory and accepts up to 128 MiB for encoding. Keep the matching decoder.

## Text results

Two frozen modes extend the measured frontier against 71 external settings with complete results across 15 collections (196 inputs). Adaptive reached **4.303× at 15.64 MB/s** and Static reached **4.272× at 18.21 MB/s**. These are geometric means of compression ratio and round-trip throughput on an Apple M4 Max.

![Text compression Pareto frontier, close-up](benchmarks/text-sweep/wide/extended/ARYM-pareto.png)

The text experiment uses reversible layout and word transforms with a libbsc Burrows–Wheeler backend on eligible streams. Other paths include PPMd and context mixing. The [frozen benchmark build](benchmarks/text-sweep#try-the-measured-text-build) is separate from the quick-start executable.

Adaptive reached the measured frontier on 13 of 15 collections. Some collections include development inputs. Timing includes startup and I/O, and some settings ran once. [Complete plot](benchmarks/text-sweep/wide/extended/ARYM-pareto-full.png) · [Logs and methodology](benchmarks/text-sweep) · [Separate PG-19 test](benchmarks/text-sweep/pgtest) · [Image results](#images)

### Earlier mixed-file experiment

| Mode | Compression ratio | Round-trip speed |
| --- | ---: | ---: |
| Dense | 7.53× | 3.13 MB/s |
| Shared | 7.50× | 4.28 MB/s |
| Turbo | 7.47× | 5.13 MB/s |

![Measured compression ratios and round-trip throughput for all 13 configurations](docs/text.png)

All three modes were on the measured size–speed frontier against ten other settings on this machine. The values are geometric means across four equally weighted groups containing 12 files outside the tuning set. These are mixed inputs, including a spreadsheet and binary data. Individual results vary. Thread budgets differ, some baselines ran once, and the graph excludes memory use. Lines connect discrete observations.

Inspect [per-file results](benchmarks/derived/per-file.csv) or recompute every text point directly from saved measurements with no external dependencies.

```sh
python3 benchmarks/audit.py
```

## How it works

On large text inputs, the encoder can separate line wrapping, mark case changes and substitute short codes for frequent words. The archive includes the information needed to reverse those transforms. A modified PPMd-I predictor estimates probabilities from recent context. Online calibration adjusts those estimates before range coding. The decoder repeats the same updates. Small inputs use a separate bitwise context mixer.

![Dense processes four blocks in sequence, Shared copies a trained model and Turbo starts four independent blocks](docs/modes.png)

Shared takes a sample from the beginnings of regions, codes it once, then copies the resulting prediction state before coding the remaining bytes in parallel. Turbo splits the original bytes first. Both can use up to four workers with the default settings.

The original question was whether three numbers could represent Shakespeare. [The decimal experiment](examples/triplet.py) converts a binary archive into three exact decimal fractions and back using Python and gmpy2. The digits carry the data. The CLI keeps the smaller binary representation.

## Images

The image programs are standalone experiments. Start with `arym-rans`. It decorrelates RGB channels, predicts from nearby pixels and codes the residuals with range asymmetric numeral systems. `arym-stripe` also splits each plane into independent horizontal bands.

```sh
build/arym-rans c input.ppm build/image.bin
build/arym-rans d build/image.bin build/restored.ppm
cmp input.ppm build/restored.ppm
```

Use canonical RGB8 PPM with the exact header `P6\nWIDTH HEIGHT\n255\n` and packed RGB bytes. Use the same image executable in both directions. Other builds include Color, Blend, Lift, Fast, Bands and Rapid.

### Image benchmark

![Three-worker compression frontier on the New Image Compression Test Set. ARYM Color, Blend and rANS extend the JPEG XL frontier.](docs/images.png)

On the 14 RGB8 images of the New Image Compression Test Set, ARYM rANS encoded at **55.6 MP/s** versus **31.5 MP/s** for JPEG XL effort 3. Both used three workers on an Apple M4 Max. The ARYM archives totaled 199,532,085 bytes versus 201,436,764 bytes for JPEG XL, a 0.95% reduction. JPEG XL effort 7 produced the smallest archives overall.

The chart shows all seven tested three-worker JPEG XL efforts and the three ARYM variants on the measured frontier. Shading connects measured points. It does not indicate performance at untested settings. Image speed covers encoding only. Text speed covers the full round trip.

[All 19 settings](benchmarks/derived/images/summary.csv) · [45 passes](benchmarks/derived/images/rounds.csv) · [630 verified round trips](benchmarks/raw/images-rerun) · [Protocol and earlier runs](benchmarks/README.md#image-rerun)

### How ARYM rANS compresses an image

**1. Use green as a reference.** In these four pixels, red, green and blue all rise together. Subtracting green leaves two constant differences. ARYM takes one more reversible step, using half the red difference to adjust the blue difference.

![Across four progressively brighter pixels, red minus green stays at +30 and blue minus green stays at −25.](docs/color.png)

**2. Predict the next value.** The next two figures use Kodak image 03, a development image outside the benchmark. Using nearby pixels and earlier errors, ARYM predicts a green value of 145. The encoder stores the error of +2. The decoder repeats the prediction and adds 2 to recover 147 exactly.

![A five-by-five patch of the green channel illustrates how the decoder recovers the bottom-right value of 147.](docs/pixel.png)

**3. Give common errors shorter codes.** On this image, 70.2% of green values were within two levels of the prediction. ARYM groups errors by local detail so that smooth areas and textured areas can use different probability tables. Within each group, rANS spends fewer bits on average on more frequent errors.

![Green-channel prediction errors cluster around zero, with 22.4% of predictions exactly right.](docs/errors.png)

**4. Encode the three channels in parallel.** Each worker predicts and encodes one transformed channel into its own rANS stream. The archive carries all three streams, their probability tables and a checksum. The decoder reverses the color transform and verifies the reconstructed file.

![Three workers independently predict values and encode their errors into three streams in one archive.](docs/parallel.png)

## License and credits

Original ARYM code is licensed under [Apache 2.0](LICENSE). The modified [PPMd sources](third_party/ppmd) carry their own license and notices. See [NOTICE](NOTICE) for attribution. Datasets and external comparison codecs are distributed separately.
