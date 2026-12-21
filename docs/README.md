# How ARYM works

## Text

[Measured text frontier](../benchmarks/text-sweep/wide/extended/ARYM-pareto.png) · [Benchmark details](../benchmarks/text-sweep) · [Earlier chart](text.png)

The three-number experiment represents an archive as exact decimals. The compressor keeps the compact binary form.

![Three numbers and their storage cost](numbers.png)

A prediction model assigns probabilities to the next symbol. The arithmetic coding example shows how a decoder uses those probabilities to recover letters.

![Letter frequencies in Shakespeare](letters.png)
![Decoding ABA with arithmetic coding](range.png)
![How Dense, Shared and Turbo handle block boundaries](modes.png)

## Images

[Measured image frontier](../benchmarks/image-sweep/ARYM-image-pareto.png) · [Benchmark details](../benchmarks/image-sweep) · [Earlier chart](images.png)

The example shows the first step of the reversible color transform. ARYM rANS also subtracts half the red difference from the blue difference with integer rounding and byte wrapping.

![Brightness changes while two color differences remain constant](color.png)

The next two illustrations use the green channel of Kodak image 03, a development image outside the 14-image benchmark. The predictor also uses earlier errors and pixels outside the illustrated patch.

![A prediction of 145 and an error of two recover 147](pixel.png)
![Distribution of prediction errors for the Kodak example](errors.png)

Each worker codes a transformed plane using a separate rANS stream. The archive includes the symbol tables and a checksum.

![Three workers predict and encode independent planes](parallel.png)
