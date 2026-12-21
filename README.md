# ARYM

Experimental lossless compression for text-heavy files and RGB images, by Arya Manjaramkar.

ARYM extends the measured frontier between compression and speed for both text and images on an Apple M4 Max. Across each full test set, no other setting we tested matched one of ARYM's published settings on both size and speed. Speed covers compressing and decompressing. ARYM still loses on some individual collections, listed below.

[Quick start](#quick-start) · [Text results](#text-results) · [Image results](#images) · [Text logs](benchmarks/text-sweep) · [Image logs](benchmarks/image-sweep) · [Diagrams](docs/README.md)

## Quick start

This builds the codecs behind the published results. You need a 64-bit ARM computer, such as an Apple silicon Mac, plus recent Clang, CMake 3.18+, Git, zlib development headers and Python 3.9+ for the tests. CMake downloads a pinned copy of [libbsc](https://github.com/IlyaGrebnov/libbsc). On macOS, run `brew install libomp` first. Without OpenMP the text codec still works but runs slower than the benchmark.

```sh
git clone https://github.com/Aryagm/ARYM.git
cd ARYM
CC=clang CXX=clang++ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Compress a text file:

```sh
export OMP_NUM_THREADS=4 OMP_THREAD_LIMIT=4
build/arym-text phase4 README.md build/demo.arym
build/arym-text d build/demo.arym build/restored.md
cmp README.md build/restored.md
```

Compress an image:

```sh
build/arym-image-quick c input.ppm image.arym
build/arym-image-quick d image.arym restored.ppm
cmp input.ppm restored.ppm
```

Images must be 8-bit RGB PPM files with the exact header `P6\nWIDTH HEIGHT\n255\n`. Transparency and metadata are not supported.

| Result name | Command |
| --- | --- |
| Text Adaptive | `arym-text phase4` |
| Text Static | `arym-text phase4-fast` |
| Image Quick | `arym-image-quick c` |
| Image Fused | `arym-image-fused c` |
| Image Fast | `arym-image-fast c` |

Rebuilt from this repository, the image codecs produced the same bytes as the benchmark on all 773 images. The text codec matched its benchmark binary on 117 files in both modes.

If the newest macOS SDK fails to link, pass `-DCMAKE_OSX_SYSROOT=/path/to/MacOSX26.5.sdk` to the first CMake command. On other processors, CMake skips these codecs and builds only the [earlier experiments](#earlier-experiments).

**Research software.** Use trusted inputs, fresh destination paths and a backup. Outputs can overwrite files. The formats are experimental, so keep the decoder that matches your archives. The text codec reads the whole input into memory and accepts up to 128 MiB.

## Text results

Two frozen modes extend the measured frontier against 71 external settings with complete results across 15 collections (196 inputs). Adaptive reached **4.303× at 15.64 MB/s** and Static reached **4.272× at 18.21 MB/s**. These are geometric means of compression ratio and round-trip throughput on an Apple M4 Max.

![Text compression Pareto frontier, close-up](benchmarks/text-sweep/wide/extended/ARYM-pareto.png)

The text experiment uses reversible layout and word transforms with a libbsc Burrows–Wheeler backend on eligible streams. Other paths include PPMd and context mixing. The [quick start](#quick-start) builds this version.

![ARYM Adaptive's size margin on every collection](benchmarks/text-sweep/wide/extended/ARYM-collections.png)

Adaptive reached the measured frontier on 13 of 15 collections. Kanzi settings beat it on Canterbury and Pizza & Chili. Eight of the 15 were downloaded after the settings were locked and share no files with the development data, and Adaptive was ahead on all eight, though by just 0.08% on Brown. The other seven, including both losses, contain development inputs. Timing includes startup and I/O, and some settings ran once.

In a [separate test](benchmarks/text-sweep/pgtest) on 100 PG-19 books, with settings locked before the books were downloaded, both modes were again on the frontier. Adaptive's files were 4.2% smaller than those of Kanzi level 7, the smallest of the 17 external settings at least as fast.

[Complete plot](benchmarks/text-sweep/wide/extended/ARYM-pareto-full.png) · [Logs and methodology](benchmarks/text-sweep)

## Images

Three frozen builds extend the measured frontier against 20 other settings with complete results. The test covers 773 images: 41 CLIC 2020 Professional photos, 100 Tecnick photos, 618 game screenshots and 14 web screenshots.

![Image compression frontier, close-up](benchmarks/image-sweep/ARYM-image-pareto.png)

| Setting | Compression | Encode MP/s | Decode MP/s | Combined MP/s |
| --- | ---: | ---: | ---: | ---: |
| JPEG XL effort 4 | 4.603× | 15.9 | 30.9 | 10.5 |
| **ARYM Quick** | 4.550× | 32.3 | 27.6 | 14.9 |
| JPEG XL effort 3 | 4.441× | 27.9 | 40.9 | 16.6 |
| **ARYM Fused** | 4.343× | 46.4 | 33.7 | 19.7 |
| JPEG-LS (HP1) | 4.248× | 41.8 | 43.4 | 21.3 |
| **ARYM Fast** | 4.225× | 50.8 | 39.8 | 22.3 |
| JPEG XL effort 2 | 4.176× | 44.0 | 60.9 | 25.6 |

These are medians of three passes on an Apple M4 Max with up to three workers, including startup and file I/O. All three builds stayed on the encoding and combined-speed frontiers in every pass.

**Where ARYM loses.** No ARYM build reaches either frontier on the web screenshots, where a simple filter plus Zstandard makes smaller files than any ARYM build and has 4.6 times the combined speed of Quick. ARYM is not on the frontier for decoding alone. Fast leads the quickest JPEG-LS setting by only about 2%, and that setting was timed once.

WebP cannot store one 20,667-pixel-tall screenshot. Its three settings are compared on the other 772 images, where ARYM keeps its frontier positions. Neural and GPU codecs were not tested, and a HALIC prototype was dropped during earlier screening because it failed lossless checks.

[Full chart](benchmarks/image-sweep/ARYM-image-pareto-full.png) · [Scores by collection](benchmarks/image-sweep/scores.csv) · [Method, raw timings and code](benchmarks/image-sweep)

### How the image codecs differ

- **Fast** makes one prediction per pixel from its neighbours.
- **Fused** blends six predictions, giving more weight to whichever worked best nearby.
- **Quick** checks each image first. Photos go through Fused. Images with 256 colors or fewer, or with a lot of repetition, go to libbsc's block-sorting compressor.

### How ARYM compresses an image

These figures show the earlier `arym-rans` codec. The newer builds keep the same steps and improve the prediction.

**1. Use green as a reference.** In these four pixels, red, green and blue all rise together. Subtracting green leaves two constant differences. ARYM takes one more reversible step, using half the red difference to adjust the blue difference.

![Across four progressively brighter pixels, red minus green stays at +30 and blue minus green stays at −25.](docs/color.png)

**2. Predict the next value.** The next two figures use Kodak image 03, a development image outside the benchmark. Using nearby pixels and earlier errors, ARYM predicts a green value of 145. The encoder stores the error of +2. The decoder repeats the prediction and adds 2 to recover 147 exactly.

![A five-by-five patch of the green channel illustrates how the decoder recovers the bottom-right value of 147.](docs/pixel.png)

**3. Give common errors shorter codes.** On this image, 70.2% of green values were within two levels of the prediction. ARYM groups errors by local detail so that smooth areas and textured areas can use different probability tables. Within each group, rANS spends fewer bits on average on more frequent errors.

![Green-channel prediction errors cluster around zero, with 22.4% of predictions exactly right.](docs/errors.png)

**4. Encode the three channels in parallel.** Each worker predicts and encodes one transformed channel into its own rANS stream. The archive carries all three streams, their probability tables and a checksum. The decoder reverses the color transform and verifies the reconstructed file.

![Three workers independently predict values and encode their errors into three streams in one archive.](docs/parallel.png)

## Earlier experiments

The default build also includes the codecs from earlier rounds. They are separate from the results above.

ARYM explores how much compression you give up when you split a file across cores. Dense keeps one evolving model. Shared gives each worker a copy of the same partially trained model. Turbo lets workers start independently.

```sh
build/arym turbo README.md build/turbo.arym
build/arym d build/turbo.arym build/restored.md
```

Choose `dense`, `shared` or `turbo` to encode. The decoder reads the mode from the archive. Small files can fall back to one stream. To see parallel operation, try a book larger than 3 MB.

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

### How the earlier text codec works

On large text inputs, the encoder can separate line wrapping, mark case changes and substitute short codes for frequent words. The archive includes the information needed to reverse those transforms. A modified PPMd-I predictor estimates probabilities from recent context. Online calibration adjusts those estimates before range coding. The decoder repeats the same updates. Small inputs use a separate bitwise context mixer.

![Dense processes four blocks in sequence, Shared copies a trained model and Turbo starts four independent blocks](docs/modes.png)

Shared takes a sample from the beginnings of regions, codes it once, then copies the resulting prediction state before coding the remaining bytes in parallel. Turbo splits the original bytes first. Both can use up to four workers with the default settings.

The original question was whether three numbers could represent Shakespeare. [The decimal experiment](examples/triplet.py) converts a binary archive into three exact decimal fractions and back using Python and gmpy2. The digits carry the data. The CLI keeps the smaller binary representation.

### Earlier image codecs

The image programs are standalone experiments. Start with `arym-rans`. It decorrelates RGB channels, predicts from nearby pixels and codes the residuals with range asymmetric numeral systems. `arym-stripe` also splits each plane into independent horizontal bands.

```sh
build/arym-rans c input.ppm build/image.bin
build/arym-rans d build/image.bin build/restored.ppm
cmp input.ppm build/restored.ppm
```

Use canonical RGB8 PPM with the exact header `P6\nWIDTH HEIGHT\n255\n` and packed RGB bytes. Use the same image executable in both directions. Other builds include Color, Blend, Lift, Fast, Bands and Rapid.

#### Earlier image benchmark

![Three-worker compression frontier on the New Image Compression Test Set. ARYM Color, Blend and rANS extend the JPEG XL frontier.](docs/images.png)

On the 14 RGB8 images of the New Image Compression Test Set, ARYM rANS encoded at **55.6 MP/s** versus **31.5 MP/s** for JPEG XL effort 3. Both used three workers on an Apple M4 Max. The ARYM archives totaled 199,532,085 bytes versus 201,436,764 bytes for JPEG XL, a 0.95% reduction. JPEG XL effort 7 produced the smallest archives overall.

The chart shows all seven tested three-worker JPEG XL efforts and the three ARYM variants on the measured frontier. Shading connects measured points. It does not indicate performance at untested settings. Image speed covers encoding only. Text speed covers the full round trip.

[All 19 settings](benchmarks/derived/images/summary.csv) · [45 passes](benchmarks/derived/images/rounds.csv) · [630 verified round trips](benchmarks/raw/images-rerun) · [Protocol and earlier runs](benchmarks/README.md#image-rerun)

## License and credits

Original ARYM code is licensed under [Apache 2.0](LICENSE). The benchmarked text codec and ARYM Quick use [libbsc](https://github.com/IlyaGrebnov/libbsc) by Ilya Grebnov for block sorting and entropy coding (Apache 2.0, downloaded at build time). The modified [PPMd sources](third_party/ppmd) carry their own license and notices. See [NOTICE](NOTICE) for attribution. Datasets and external comparison codecs are distributed separately.
