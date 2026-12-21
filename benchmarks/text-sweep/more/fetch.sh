#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p data
for f in brown reuters; do
 curl -fsSL https://raw.githubusercontent.com/nltk/nltk_data/gh-pages/packages/corpora/$f.zip -o $f.zip
done
curl -fsSL https://www.statmt.org/wmt13/test.tgz -o wmt.tgz
curl -fsSL https://www.cs.cornell.edu/people/pabo/movie-review-data/review_polarity.tar.gz -o movie.tgz
curl -fsSL https://pizzachili.dcc.uchile.cl/texts/nlang/english.50MB.gz -o pizza.gz
for f in test validation train; do
 curl -fsSL "https://huggingface.co/datasets/Salesforce/wikitext/resolve/main/wikitext-2-raw-v1/$f-00000-of-00001.parquet" -o $f.parquet
done
shasum -a 256 -c sources.sha256
uv run --with pyarrow python prepare.py
