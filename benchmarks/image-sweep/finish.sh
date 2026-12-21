set -eu
cd "$(dirname "$0")"
python3 score.py --choose >first.txt
cp scores.csv first.csv
for t in 2 3; do
 caffeinate -i python3 run.py "$t" $(cat repeat.txt) >>progress.log
done
python3 score.py >summary.txt
python3 graph.py
cp fetched inputs.jsonl
zip -q -r results.zip *.py *.sh *.md *.txt *.csv *.html *.json *.jsonl *.log
mkdir -p pilot
cp ../lock.json ../manifest.json ../frozen.bundle pilot/
zip -q -r results.zip pilot
unzip -tq results.zip
