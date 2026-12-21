# ARYM expanded text comparison

The headline compares one setting, frozen ARYM Layout Adaptive (Layout2), against external settings. Each group gets its own frontier. Another setting dominates if at least as fast and at least as compact and strictly better on at least one axis. ARYM variants never count as external rivals. The sensitivity column in summary.csv lists ARYM settings that would qualify individually against those rivals.

The 15 groups contain 196 separately coded inputs. See the original texts and more READMEs for grouping, source preparation and overlap. The corpora include prior development inputs, grouped short documents, and six language streams in the WMT13 aggregate. They are not independent holdouts. Timing is CLI wall time including startup and file I/O on one Apple M4 Max, with up to four requested workers, no CPU pinning. Round-trip MB/s divides total original decimal MB by summed encode and decode seconds. Ratios divide total input bytes by total archive bytes. Every recorded decode matched the original outside the timer. Archive size assumes installed resources. WRT uses a 465,211-byte external dictionary. Method names bzip29, lz41 and lz49 denote bzip2 level 9 and LZ4 levels 1 and 9. Lowercase zstd settings are single-threaded.

## Screening and confirmation

Original 17 external settings use three-pass medians. Additional settings were screened once. The first part of the screen used a 120-second setting cap. After interruption during xz9e, the partial Gutenberg group and anomalously long Dickens group were set aside in interrupted and restarted. Remaining runs used the same overall ceiling and a per-group limit of 1.8 times the slowest original ARYM variant's elapsed time, with a 200 ms minimum, to focus on potential domination. Timed-out groups are excluded. BSC 64 MB blocks and single-thread Kanzi 6/7 auto extras were restricted to Pizza & Chili. See status.csv for every attempted combination. A partial row in raw.csv never suffices to score a collection.

Three shuffled rechecks replaced initial scores for Layout2, selected ARYM variants, the smallest external archive at least as fast as the initial Layout2, and settings with equal or smaller archives and at least 75% of the speed of Layout2 or an originally qualifying ARYM variant. Each file is tested individually. Recheck medians take precedence. This is an exploratory comparison across sessions, with unequal coverage and no claim of exhaustiveness. Small timings are sensitive to system load.

## Files

The supplemental log is raw.csv. The repeated timings are in confirm.csv. External competitors, archive sizes, throughput, pass counts and dominators appear in scores.csv. Positive margins in margins.csv mean a smaller ARYM archive relative to the smallest equally fast or faster external rival. The first-pass assessment is in initial.txt. The original logs are under texts and more. The abandoned initial polling timer attempt is excluded.

Run python3 wide/analyze.py followed by python3 wide/chart.py to rebuild the tables and interactive results from the packaged logs. Timing and binary checks require the original workspace. The screening commands are in plan.json, relative to expanded/prose/full. The BSC-M03 build uses upstream commit cb2c2a296ebd3d74e19d3a98a839c8c2b3e1851b. No input corpora or executables are redistributed.
