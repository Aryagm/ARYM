# ARYM additional text benchmarks

The six collections contribute 29 input streams. Each is an independent archive. The WMT13 combined row sums six separate archives and times, with no shared history across languages. The groupings are benchmark choices. Results for grouped streams cannot predict the cost of individually archiving short documents.

- WikiText-2 Raw uses all rows of each published split in order, joined without an added separator and encoded as UTF-8. No training is performed.
- WMT13 uses all 3,000 newstest2013 source segments in each of Czech, German, English, Spanish, French and Russian. SGML wrappers are removed and entities decoded. One newline follows each segment.
- Brown uses all 500 files grouped by genre with part-of-speech tags removed. Original token spacing is retained.
- NLTK Reuters uses all 10,788 documents grouped by training and test split.
- Cornell polarity v2 uses all 2,000 processed reviews grouped by polarity.
- Pizza & Chili English uses the published 50 MiB prefix unchanged. Previously used for development. Its contents may overlap Gutenberg texts.
- Within each Brown, Reuters or Cornell group, documents are in filename order separated by a newline. Only these prepared bytes were tested for losslessness.

## Method

The PG-19 executable hashes and settings were reused. Layout1 and Layout2 are the frozen ARYM Static and Adaptive hybrids with libbsc. Speed1/2 disable reflow. Repeat1/2 are experimental repeat variants. All six count individually alongside 17 competitor settings. Commands and SHA-256 hashes are in jobs.json. The worker cap requested is four, actual worker use varies by codec. CLI wall time includes process launch and file I/O. Pass 0 warms every method once on the WikiText test split. Passes 1–3 shuffle the input and method order. Each decode is verified against the input outside the timer. The report checks that archive hashes match across passes.

Ratio divides total input bytes by total archive bytes. Speed is the median across passes of total input MB divided by combined encode and decode seconds. A setting is dominated if another achieves an equal or smaller archive at equal or greater speed with at least one strict improvement. A small timing change can switch which variant qualifies, especially for identical sizes. The frontier applies only to these settings and this hardware.

## Reproduction

Run python3 report.py, python3 compare.py and python3 chart.py to regenerate scores and the interactive plot from raw.csv. Running sh fetch.sh downloads the inputs using curl and prepares them with uv and PyArrow. See sources.sha256 for original download hashes. To repeat timings, use a separate clean copy of the original workspace with matching executables and pgtest/freeze.json, then run python3 more/run.py from the push directory. The script refuses to overwrite raw.csv. No binaries or corpus files are bundled.

## Interpreting WMT13

The frozen encoder switches backends at 393,216 bytes in this mode. Czech, German, English and Spanish fall below that cutoff and use PPM (PR). French and Russian use libbsc (PT). Language and backend effects therefore cannot be separated here. All six ARYM variants produce identical archives on the four smaller languages. The fastest of them can change simply from timing noise.
