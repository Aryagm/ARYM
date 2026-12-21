# How ARYM works

## Text

[Measured text frontier](../benchmarks/text-sweep/wide/extended/ARYM-pareto.png) · [Benchmark details](../benchmarks/text-sweep) · [Earlier chart](text.png)

Compress Shakespeare, split the archive into thirds and write each part as an exact decimal. The decimals restore the book exactly but take 2.4 times the space of the binary archive.

![Three numbers and their storage cost](text/1-numbers.png)

Compression comes from prediction. Likely letters cost fewer bits, and arithmetic coding turns those odds into a number.

![Letter frequencies in Shakespeare](text/2-letters.png)
![Decoding ABA with arithmetic coding](text/3-range.png)

ARYM first rewrites the text reversibly. The example is simplified.

![Line breaks, capitals and common words are rewritten](text/4-rewrite.png)

Larger prose files then go through libbsc's Burrows–Wheeler transform, which sorts the text so that similar contexts sit together. Smaller ones mostly use PPMd. This figure sorts the original text. ARYM sorts the rewritten version.

![Sorting Shakespeare groups the letter t before he](text/5-sorting.png)

[Size margin on every collection](../benchmarks/text-sweep/wide/extended/ARYM-collections.png) · [Script for these figures](text/make.py) · [Earlier block modes](modes.png)

## Images

[Measured image frontier](../benchmarks/image-sweep/ARYM-image-pareto.png) · [Benchmark details](../benchmarks/image-sweep) · [Earlier chart](images.png)

The example shows the first step of the reversible color transform. ARYM rANS also subtracts half the red difference from the blue difference with integer rounding and byte wrapping.

![Brightness changes while two color differences remain constant](color.png)

The next two illustrations use the green channel of Kodak image 03, a development image outside the 14-image benchmark. The predictor also uses earlier errors and pixels outside the illustrated patch.

![A prediction of 145 and an error of two recover 147](pixel.png)
![Distribution of prediction errors for the Kodak example](errors.png)

Each worker codes a transformed plane using a separate rANS stream. The archive includes the symbol tables and a checksum.

![Three workers predict and encode independent planes](parallel.png)
