#!/bin/sh
# Tester contract: play.sh APP OUT_DIR NAME FRAMES. Opens the .app through LaunchServices with `open`, as Finder does, and plays its
# built-in replay as fast as it goes. Leaves OUT_DIR/NAME.sav (the done line), NAME.stats.json, NAME.png (the last frame, 1280 by 720),
# NAME.last-run.json and snapshots in OUT_DIR/NAME/. Saves go to a folder of the run's own, not the player's.
#   KEEL_MAC_ARCH=x86_64   runs the Intel half, under Rosetta on Apple silicon
#   KEEL_PACE=live         plays at 60 frames a second and draws each one, for frame times
set -eu
app=$1; out=$2; name=$3; frames=$4
step=${KEEL_SNAP_EVERY:-1800}
snaps=$(node -e "const f=+process.argv[1],s=+process.argv[2],a=[];for(let i=s;i<f;i+=s)a.push(i);a.push(f);console.log(a.join(','))" "$frames" "$step")
run=$(cd "$out" && pwd)/$name.run
rm -rf "$run"
mkdir -p "$run" "$out/$name"
rm -f "$out/$name"/snap-*.json
set -- -n -W
[ -n "${KEEL_MAC_ARCH:-}" ] && set -- "$@" --arch "$KEEL_MAC_ARCH"
[ -n "${KEEL_PACE:-}" ] && set -- "$@" --env "KEEL_PACE=$KEEL_PACE"
open "$@" --stderr "$run/stderr.txt" --env "KEEL_OUT=$run" --env "KEEL_SAVE_DIR=$run/saves" --env "KEEL_SNAPS=$snaps" --env "KEEL_SHOTS=$frames" --env KEEL_QUIT=1 "$app"
[ -f "$run/report.json" ] || { echo "no report: $(cat "$run/stderr.txt" 2>/dev/null)" >&2; exit 1; }
cp "$run/report.json" "$out/$name.sav"
cp "$run/stats.json" "$out/$name.stats.json" 2>/dev/null || true
cp "$run/last-run.json" "$out/$name.last-run.json" 2>/dev/null || true
cp "$run/game-$frames.png" "$out/$name.png" 2>/dev/null || true
cp "$run"/snap-*.json "$out/$name/" 2>/dev/null || true
