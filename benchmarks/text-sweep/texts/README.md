# ARYM text comparison

The same 23 CLI settings as the PG-19 test, verified against the frozen executable hashes before each sweep. No parameter changes or per-book selection. The primary settings are Layout1 (ARYM Layout Static) and Layout2 (ARYM Layout Adaptive). Speed1/2 disable reversible reflow. Repeat1/2 change the repeat predictor. These six ARYM variants count as separate competitors for the frontier. The remaining 17 settings use BSC, Kanzi, PPMd and Zstandard. Multiple settings sometimes produce identical sizes, so timing noise can determine which appears on the frontier. The small-file CLI timings include process launch and disk I/O.

## Inputs

- Canterbury uses all four .txt files in the standard corpus. The SHA1SUM file was verified. Canterbury Large uses bible.txt and world192.txt. Both Canterbury pools these six files for convenience, without counting either group twice. It is a custom aggregate. See https://www.corpus.canterbury.ac.nz/descriptions/
- Calgary uses book1, book2, news and paper1 through paper6 in their native forms. The technical texts retain formatting commands. Bibliography records, code, transcripts and binary files are excluded.
- Silesia Dickens uses just the plain-text Dickens collection. The dictionary (41 MB) and non-prose or binary inputs including the Reymont PDF are excluded. This run keeps individual inputs under 11 MB.
- Gutenberg novels combines existing Project Gutenberg texts 1184 and 135. This is a development check, not an official corpus.
- The four NLTK collections include every .txt file in each published archive, untouched. nltk/sources.json records URLs, ZIP hashes and inventories. WebText contains mixed material, including chat and reviews. The NLTK books include titles present in earlier benchmarks. These results are descriptive and should not be counted as independent test sets.

## Scoring

Each sweep warms each configuration on one file. Passes 1–3 use deterministic shuffled execution. Each file is encoded independently, then decoded and byte-compared outside timing. The aggregate compression ratio is total source bytes divided by total archive bytes, including headers. The speed is original decimal MB divided by the median of three whole-group sums of encode and decode seconds. No geometric averaging. Dominance requires at least the same ratio and speed and a strict improvement in one. The frontier_passes column counts individual runs, which can differ from the median ranking. Speed is wall time on one Apple M4 Max with up to four requested workers and no CPU pinning. These are measurements against the listed settings, not world records.

## Files

raw.csv and nltk/raw.csv include all timings, archive sizes, tags and hashes. jobs.json in each directory contains commands, inputs and hashes. Run report.py followed by chart.py to regenerate the tables and chart locally from the logs. Rerunning the encoders requires the original workspace, pgtest/freeze.json, the input files and matching executables. Run texts/run.py and then texts/get.py and texts/extra.py from the push directory in a clean copy. Raw log files are created exclusively. No corpora or binaries are included.
