# Resume after the pause: downloads first, then pass 1, then the repeats.
set -eu
cd "$(dirname "$0")/.."
( while :; do echo "$(date '+%F %T') $(pmset -g batt | head -1 | cut -d"'" -f2) load=$(sysctl -n vm.loadavg)"; sleep 30; done ) >>full/conditions.log &
mon=$!
trap 'kill $mon' EXIT
python3 full/fetch.py >>full/resume.log 2>&1
echo "$(date) downloads done, timing resumes" >>full/resume.log
caffeinate -i python3 full/run.py 1 >>full/progress.log 2>>full/resume.log
sh full/finish.sh >>full/resume.log 2>&1
echo "$(date) finished" >>full/resume.log
