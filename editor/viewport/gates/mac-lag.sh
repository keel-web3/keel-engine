#!/bin/sh
# The E3 lag gate on Mac: click to light on the screen, the shell against a plain window. [private]
#   viewport/gates/mac-lag.sh <outdir> [clicks]
cd "$(dirname "$0")/../.." || exit 1
out=$1; n=${2:-120}; here=$PWD
tool=e0/build/gates/mac-latency
vp=$here/viewport/build/keel-viewport
mkdir -p "$out" viewport/build/gates
clang++ -std=c++20 -fobjc-arc -O2 viewport/gates/bare-mac.mm e0/shared/native/present_mac.mm -framework AppKit -framework IOSurface -framework QuartzCore -o viewport/build/gates/bare-mac || exit 1
base=$(mktemp -d)
project=$base/orbit-run
cp -R fixtures/orbit-run "$project"
log=$base/shell.log
electron=$here/shell/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron
(cd shell && KEEL_VP_PROBE=1 KEEL_E0_PROBE=1 KEEL_E0_NOFOCUS=1 KEEL_USER_DATA="$base/data" KEEL_PROJECT="$project" exec "$electron" . > "$log" 2>&1) & owner=$!
sleep 7
at=$(grep -a '^vp-rect' "$log" | tail -1) # vp-rect x y w h, points in the window
set -- $at
"$tool" latency "$owner" "KEEL" $((${2%.*} + ${4%.*} / 2)) $((${3%.*} + 10)) "$n" | tee "$out/lag-shell.json"
kill "$owner"; sleep 2
pkill -f "$vp"; sleep 1
list=$(ls "$project"/.keel/local/assets/*7*.txt | head -1)
KEEL_VP_PROBE=1 KEEL_E0_PROBE=1 viewport/build/gates/bare-mac "$vp" "$list" "$(basename "$list" .txt)" & pid=$!
sleep 3
"$tool" latency "$pid" "KEEL bare" 550 50 "$n" | tee "$out/lag-bare.json"
kill "$pid"; pkill -f "$vp"
