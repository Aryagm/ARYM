# Lossless text sweep

[Full plot](wide/extended/ARYM-pareto-full.png) · [Every collection](wide/extended/ARYM-collections.png) · [Aggregate CSV](wide/extended/aggregate.csv) · [Per-collection scores](wide/extended/scores.csv) · [Frozen source](pgtest/frozen)

The main comparison includes two frozen ARYM modes and 71 external settings with results on all 15 collections. Each input is compressed separately. Within a collection, divide total input bytes by total archive bytes for ratio and decimal input MB by summed encode and decode seconds for throughput. Take geometric means across collections. A setting dominates another if it is at least as good on both axes and strictly better on one. Lines between points are visual guides. File I/O and CLI startup are timed, byte checks are outside timing. Apple M4 Max, up to four requested workers, no pinning.

Layout2 (Adaptive) was undominated by measured external settings on 13 collections. Kanzi settings dominated it on Canterbury and Pizza & Chili. Layout1 (Static) qualified on 11. These counts include partially covered competitors wherever they finished. They differ from the aggregate, which requires complete coverage. No significance test was applied. Some results are single passes and timings span sessions. Eight collections (Reuters, State of the Union, Inaugural, WikiText-2, Cornell, WMT13, WebText and Brown) were downloaded after [the settings were frozen](pgtest/freeze.json). Layout2 was undominated on all eight. The other seven contain development inputs. NLTK Gutenberg is one of them because it includes books used earlier, such as Alice in Wonderland and Paradise Lost. The `new_after_freeze` column in [margins.csv](wide/extended/margins.csv) records the split.

## Evidence

- [Initial collections](texts/README.md) and [six additional groups](more/README.md) document preparation. Original measurements are in [texts](texts/raw.csv), [NLTK](texts/nltk/raw.csv) and [more](more/raw.csv).
- [Expanded protocol](wide/README.md), [screen](wide/raw.csv), [timeouts](wide/status.csv), [confirmation](wide/confirm.csv) and [Fast-LZMA2 and LZHAM](wide/additional.csv). The [last six settings](wide/extended/README.md) ran once each. Earlier charts and tables outside wide/extended predate those additions.
- [PG-19](pgtest/README.md) is a separate 100-book test with 17 external settings. Its [raw data](pgtest/raw.csv) and [summary](pgtest/summary.csv) are outside the 15-collection means.

## Recompute from saved results

Run from the repository root with Python 3 and rsvg-convert for PNG output.

```sh
cd benchmarks/text-sweep/wide
python3 analyze.py
python3 extend.py
python3 extended/pareto.py
python3 extended/bars.py
```

The first stage uses the original summary JSON and expanded raw logs. The next adds six settings. `pareto.py` writes the aggregate CSV and both plots. `bars.py` compares Adaptive with the smallest external archive at equal or higher speed on each collection and PG-19. Original runners require the historical workspace, datasets and external executables. Installed paths are omitted from public manifests, so the original freeze file hash in lock.sha256 applies to the private manifest. Measurements are unchanged.

## Try the measured text build

Use [libbsc](https://github.com/IlyaGrebnov/libbsc/tree/6542faafd0c235975e77e219c77f8227f770fe91) with OpenMP. Set BSC_INCLUDE to the directory containing libbsc.h, BSC_LIB to the static library path and OMP_LIB to the OpenMP library path. Use a compatible C++ compiler for LTO objects (Clang 21 for our libbsc). From the repository root run

```sh
cd benchmarks/text-sweep/pgtest/frozen
sh build.sh
export OMP_NUM_THREADS=4 OMP_THREAD_LIMIT=4
./arym phase4 input.txt adaptive.bin
./arym phase4-fast input.txt static.bin
./arym d adaptive.bin restored.txt
cmp input.txt restored.txt
```

Use trusted inputs and the same experimental decoder. The frozen source includes modified PPMd under its [upstream license](pgtest/frozen/ppmd/LICENSE). The root CMake build also produces this codec as `arym-text`. Its archives matched the frozen binary on 117 files in both modes. The other root text target, `arym`, is an earlier experiment.
