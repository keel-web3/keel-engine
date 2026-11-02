#!/bin/sh
# The shared gate: a target's ROM plays a replay on its tester, and its checkpoints are held to the same cut's native run.
# Usage: compiler/test/replay_gate.sh TARGET ENTRY REPLAY OUT_DIR [SCREENSHOT_FRAMES...]
# A tester is `testers/<name>/play.sh ROM OUT_DIR NAME FRAMES`, or the one a pack names.
# KEEL_APK_BUILD (on Android) keeps one native tree across the builds here.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
molten="$here/../build/molten"
target=$1; entry=$2; replay=$3; out=$4
shift 4
# What the target needs installs on first use (`molten tools`). 2 says the rest isn't for this machine, and its tester
# reaches the PC as before; a failed install, an owner file that isn't here and a locked target stop the gate.
"$molten" tools install "$target" >&2 || { got=$?; [ "$got" -eq 2 ] || exit "$got"; }
info=$("$molten" targets --json)
KEEL_TESTER_HOME=$(node -e "
const t = JSON.parse(process.argv[1]).targets.find((x) => x.id === process.argv[2])
console.log((t?.tools ?? []).find((x) => x.role === 'tester' && x.state === 'installed')?.dir ?? '')" "$info" "$target")
export KEEL_TESTER_HOME
tester=$(node -e "
const t = JSON.parse(process.argv[1]).targets.find((x) => x.id === process.argv[2])
if (!t) { console.error('no target ' + process.argv[2]); process.exit(1) }
console.log(t.testerCmd || process.argv[3] + '/../testers/' + t.tester + '/play.sh')" "$info" "$target" "$here")
built() { node -e "console.log(JSON.parse(process.argv[1]).rom)" "$1"; }
mkdir -p "$out"
rom=$(built "$("$molten" build --target "$target" "$entry" -o "$out/full" --replay "$replay" --json)")
frames=$(node -e "console.log(JSON.parse(require('fs').readFileSync(process.argv[1],'utf8')).frames)" "$replay")
sh "$tester" "$rom" "$out" full "$frames"
case "$tester" in
  */chrome/play.sh) node "$here/ts/replay-compare.mjs" "$out/full.json" "$replay"; exit ;;
esac
# A tester whose report isn't battery RAM brings its own compare.
compare=$(dirname "$tester")/compare.mjs
[ -f "$compare" ] || compare=$here/replay_compare.mjs
# The pictures are wanted whichever way this goes, and the gate's result stands after them.
status=0
node "$compare" "$out/full" "$out/full.sav" "$replay" "$molten" || status=$?
for f in "$@"; do
  rom=$(built "$("$molten" build --target "$target" "$entry" -o "$out/at$f" --replay "$replay" --frames "$f" --json)")
  sh "$tester" "$rom" "$out" "at$f" "$f"
done
exit $status
