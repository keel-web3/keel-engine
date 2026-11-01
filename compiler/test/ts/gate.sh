#!/bin/bash
# M7's gate: terrain, flight and the maths on C++, WASM and TS, in Node and in real browsers.
# Usage: test/ts/gate.sh OUT_DIR [chrome firefox ...]. SKIP_WASM=1 leaves WASM to another run and says so.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
compiler="$(cd "$here/../.." && pwd)"
out="$1"; shift
molten="$compiler/build/molten"
flags="-std=c++20 -O2 -ffp-contract=off"
fails=0
same() { if [ "$2" = "$3" ]; then echo "pass  $1 ($2)"; else echo "FAIL  $1: $2 vs $3"; fails=$((fails + 1)); fi; }
rm -rf "$out"; mkdir -p "$out/page" "$out/gen" "$out/fly"
export MOLTEN_PATH="$compiler/examples"

for n in maths terrain flight; do
  src="$compiler/examples/$n.mol"; [ $n = maths ] && src="$here/maths.mol"
  "$molten" build --target browser "$src" -o "$out/b-$n" --partial --keep-all > /dev/null || { echo "FAIL  browser build $n"; exit 1; }
  cp "$out/b-$n/game.js" "$out/page/$n.js"
  cp "$out/b-$n/molten.js" "$out/page/molten.js"
  "$molten" build --target ts "$src" -o "$out/t-$n" --partial --keep-all > /dev/null || { echo "FAIL  ts build $n"; fails=$((fails + 1)); }
done
cp "$here/proof.js" "$here/index.html" "$out/page/"
node "$here/../evidence/flight-expand.mjs" "$out/fly"
cp "$out/fly/flight-replay.bin" "$here/../evidence/flight-replay.json" "$out/page/"

want_terrain=63733b08a9694f78
want_flight="$(node --experimental-strip-types --no-warnings "$here/../evidence/flight-replay.mjs")"
echo "      real TS flight replay: $want_flight"
"$molten" build --target cpp "$here/maths.mol" -o "$out/gen" --partial --keep-all > /dev/null || fails=$((fails + 1))
"$molten" build --target cpp "$compiler/examples/terrain.mol" -o "$out/gen" > /dev/null || fails=$((fails + 1))
"$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/gen" --partial --keep-all > /dev/null || fails=$((fails + 1))
clang++ $flags -I"$out/gen" "$here/sweep.cpp" -o "$out/sweep" || fails=$((fails + 1))
"$out/sweep" > "$out/sweep.native"
clang++ $flags -I"$out/gen" "$out/gen/maths.check.cpp" -o "$out/check" && "$out/check" | sed 's/^/      native vectors: /' || { echo "FAIL  native vectors"; fails=$((fails + 1)); }
clang++ $flags -I"$out" -I"$here/../evidence" "$here/../evidence/compare.cpp" -o "$out/terrain_native" || fails=$((fails + 1))
same "terrain, native" "$("$out/terrain_native")" "$want_terrain"
clang++ $flags -I"$out/gen" -I"$out/fly" -I"$here/.." "$here/../evidence/flight_compare.cpp" -o "$out/fly/native" || fails=$((fails + 1))
same "flight, native" "$("$out/fly/native" "$out/fly/flight-replay.bin" | cut -d' ' -f1)" "$want_flight"
grep fused_differs "$out/sweep.native" | sed 's/^/      /'
if [ "$(grep fused_differs "$out/sweep.native" | cut -d' ' -f2)" = 0 ]; then echo "FAIL  the sweep can't tell fused from not"; fails=$((fails + 1)); fi

if [ "${SKIP_WASM:-}" = 1 ]; then
  echo "skip  WASM, in this run"
else
  (cd "$out" && emcc $flags -I"$out/gen" "$here/sweep.cpp" -sNODERAWFS=1 -o sweep.cjs) || fails=$((fails + 1))
  node "$out/sweep.cjs" > "$out/sweep.wasm.txt"
  same "maths sweep, wasm" "$(shasum "$out/sweep.wasm.txt" | cut -d' ' -f1)" "$(shasum "$out/sweep.native" | cut -d' ' -f1)"
  (cd "$out" && emcc $flags -I"$out/gen" "$out/gen/maths.check.cpp" -sNODERAWFS=1 -o check.cjs) && node "$out/check.cjs" | sed 's/^/      wasm vectors: /' || { echo "FAIL  wasm vectors"; fails=$((fails + 1)); }
  (cd "$out" && emcc $flags -I"$out" -I"$here/../evidence" "$here/../evidence/compare.cpp" -o terrain.cjs) || fails=$((fails + 1))
  same "terrain, wasm" "$(node "$out/terrain.cjs")" "$want_terrain"
  (cd "$out/fly" && emcc $flags -I"$out/gen" -I"$out/fly" -I"$here/.." "$here/../evidence/flight_compare.cpp" -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -o flight.cjs) || fails=$((fails + 1))
  same "flight, wasm" "$(cd "$out/fly" && node flight.cjs flight-replay.bin | cut -d' ' -f1)" "$want_flight"
fi

judge() { node "$here/judge.mjs" "$1" "$2" "$out/sweep.native" "$want_terrain" "$want_flight" || fails=$((fails + 1)); }
node "$here/proof-node.mjs" "$out/page" > "$out/node.json" || fails=$((fails + 1))
judge "TS in Node" "$out/node.json"
for b in "$@"; do
  node "$compiler/testers/chrome/play.mjs" "$out/page" "$out" "proof-$b" "" "$b" || fails=$((fails + 1))
  judge "TS in $b" "$out/proof-$b.json"
done
echo "gate: $fails failed"
[ "$fails" = 0 ]
