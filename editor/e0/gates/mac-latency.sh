#!/bin/sh
# Gate 4 on Mac: same click tool against a bare viewport window and against each shell. [private]
# usage: gates/mac-latency.sh outdir
cd "$(dirname "$0")/.." || exit 1
out=$1; n=${2:-120}
vp=build/viewport/keel-e0-viewport; tool=build/gates/mac-latency
KEEL_E0_PROBE=1 $vp --mode bare --port 0 --size 1280x720 & pid=$!
sleep 2; $tool latency $pid "bare viewport" 320 36 $n | tee "$out/latency-bare.json"; kill $pid; sleep 1
(cd electron && KEEL_E0_PROBE=1 KEEL_E0_NOFOCUS=1 npx electron . ) & sleep 5
pid=$(pgrep -f 'keel-e0-viewport --port' | head -1)
owner=$(pgrep -f 'Electron.app/Contents/MacOS/Electron \.' | head -1)
$tool latency $owner "(Weft)" 700 62 $n | tee "$out/latency-electron.json"
kill $owner; sleep 1
KEEL_E0_PROBE=1 KEEL_E0_NOFOCUS=1 build/qt/keel-e0-qt & pid=$!
sleep 3; $tool latency $pid "(Qt)" 700 70 $n | tee "$out/latency-qt.json"; kill $pid
