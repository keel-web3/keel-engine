#!/bin/bash
# The step 7 evidence. Nothing here is hard-coded except the digest M0 published, which is what's being matched.
# Usage: test/evidence/run.sh [path to a height.ts, default the pinned copy]
set -u
here="$(cd "$(dirname "$0")" && pwd)"
compiler="$(cd "$here/../.." && pwd)"
out="$compiler/build/evidence"
molten="${MOLTEN_BIN:-$compiler/build/molten}"
height="${1:-$here/height.ts}"
want=63733b08a9694f78
flags="-std=c++20 -O2 -ffp-contract=off"
fails=0
pass() { echo "pass  $1"; }
fail() { echo "FAIL  $1"; fails=$((fails + 1)); }
same() { if [ "$2" = "$3" ]; then pass "$1 ($2)"; else fail "$1: $2 vs $3"; fi; }
hash() { shasum -a 256 "$1" | cut -d' ' -f1; }

rm -rf "$out"
mkdir -p "$out/gen" "$out/gen2" "$out/n1" "$out/n2" "$out/w1" "$out/w2" "$out/other"

# Compiler output: two builds, one of them from a different folder and a different copy of the source.
"$molten" build --target cpp "$compiler/examples/terrain.mol" -o "$out/gen" > /dev/null || fail "build terrain without --partial"
"$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/gen" --partial > /dev/null || fail "build ship"
cp "$compiler"/examples/*.mol "$out/other/"
cp -R "$compiler/examples/vectors" "$out/other/vectors"
(cd "$out/other" && "$molten" build --target cpp terrain.mol -o ../gen2 > /dev/null && "$molten" build --target cpp ship.mol -o ../gen2 --partial > /dev/null) || fail "second build"
same "terrain.hpp byte-identical across builds" "$(hash "$out/gen/terrain.hpp")" "$(hash "$out/gen2/terrain.hpp")"
same "ship.hpp byte-identical across builds" "$(hash "$out/gen/ship.hpp")" "$(hash "$out/gen2/ship.hpp")"

# Native, twice.
for n in n1 n2; do
  clang++ $flags -I"$out" -I"$here" "$here/compare.cpp" -o "$out/$n/compare" || fail "native compile"
done
same "native binary byte-identical" "$(hash "$out/n1/compare")" "$(hash "$out/n2/compare")"
native="$("$out/n1/compare")"
same "native digest is the M0 digest" "$native" "$want"

# The guard in molten.hpp: a build that forgets the flag still gets the right bits on clang.
clang++ -std=c++20 -O2 -I"$out" -I"$here" "$here/compare.cpp" -o "$out/n1/no_flag" || fail "no-flag compile"
same "digest without the flag, under clang" "$("$out/n1/no_flag")" "$want"

# WASM, twice.
if command -v emcc > /dev/null; then
  for n in w1 w2; do
    (cd "$out/$n" && emcc $flags -I"$out" -I"$here" "$here/compare.cpp" -o compare.cjs) || fail "emcc compile"
  done
  same "wasm byte-identical" "$(hash "$out/w1/compare.wasm")" "$(hash "$out/w2/compare.wasm")"
  same "wasm loader byte-identical" "$(hash "$out/w1/compare.cjs")" "$(hash "$out/w2/compare.cjs")"
  wasm="$(node "$out/w1/compare.cjs")"
  same "wasm digest is the M0 digest" "$wasm" "$want"
else
  fail "emcc isn't installed"
fi

# The real game code.
if [ -n "$height" ] && [ -f "$height" ]; then
  real="$(node --experimental-strip-types --no-warnings "$here/compare.mjs" "$height")"
  same "real height.ts digest" "$real" "$want"
else
  fail "no height.ts given, so the real game code wasn't run"
fi

# A planted change has to move the digest, or the digest proves nothing.
mkdir -p "$out/planted/gen"
cp "$compiler"/examples/*.mol "$out/planted/"
cp -R "$compiler/examples/vectors" "$out/planted/vectors"
sed -i '' 's/{ 0.52 }/{ 0.53 }/' "$out/planted/terrain.mol"
"$molten" build --target cpp "$out/planted/terrain.mol" -o "$out/planted/gen" > /dev/null || fail "build planted"
clang++ $flags -I"$out/planted" -I"$here" "$here/compare.cpp" -o "$out/planted/compare" || fail "planted compile"
planted="$("$out/planted/compare")"
if [ "$planted" != "$want" ]; then pass "planted amplitude change moves the digest ($planted)"; else fail "planted change didn't move the digest"; fi

# The ship rules beside the hand-lowered ones.
clang++ $flags -I"$out" -I"$here" "$here/ship_compare.cpp" -o "$out/ship_compare" || fail "ship compile"
if result="$("$out/ship_compare")"; then pass "ship rules match the hand-lowered ones: $result"; else fail "ship rules: $result"; fi

# Vectors from the real height.ts, and every always line, natively.
mkdir -p "$out/check"
clang++ $flags -I"$out/gen" "$out/gen/terrain.check.cpp" -o "$out/check/terrain" || fail "terrain check compile"
if result="$("$out/check/terrain")"; then pass "terrain vectors and always lines, native: $result"; else fail "terrain check: $result"; fi

# The same in WASM, through the file --target wasm writes, and that file twice.
"$molten" build --target wasm "$compiler/examples/terrain.mol" -o "$out/w1/t" > /dev/null || fail "wasm build terrain"
"$molten" build --target wasm "$compiler/examples/terrain.mol" -o "$out/w2/t" > /dev/null || fail "wasm build terrain, twice"
same "terrain.wasm byte-identical" "$(hash "$out/w1/t/terrain.wasm")" "$(hash "$out/w2/t/terrain.wasm")"
same "terrain.mjs byte-identical" "$(hash "$out/w1/t/terrain.mjs")" "$(hash "$out/w2/t/terrain.mjs")"
result="$(node "$here/wasm-check.mjs" "$out/w1/t/terrain")"
same "terrain checks agree, native and wasm" "$result" "$("$out/check/terrain" | tail -1)"

# The flight rule against the real TS, by replay. The same recorded sticks, every tick of every ship.
mkdir -p "$out/fly"
node "$here/flight-expand.mjs" "$out/fly" || fail "flight expand"
ts="$(node --experimental-strip-types --no-warnings "$here/flight-replay.mjs")"
pass "TS flight replay ran ($ts)"
clang++ $flags -I"$out/gen" -I"$out/fly" -I"$here/.." "$here/flight_compare.cpp" -o "$out/fly/native" || fail "flight compile"
line="$("$out/fly/native" "$out/fly/flight-replay.bin")"
echo "      $line"
same "compiled fly rule against TS, native" "$(echo "$line" | cut -d' ' -f1)" "$ts"
same "hand C++ against TS, native" "$(echo "$line" | cut -d' ' -f2)" "$ts"
(cd "$out/fly" && emcc $flags -I"$out/gen" -I"$out/fly" -I"$here/.." "$here/flight_compare.cpp" -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -o flight.cjs) || fail "flight emcc"
line="$(cd "$out/fly" && node flight.cjs flight-replay.bin)"
same "compiled fly rule against TS, wasm" "$(echo "$line" | cut -d' ' -f1)" "$ts"
same "hand C++ against TS, wasm" "$(echo "$line" | cut -d' ' -f2)" "$ts"
"$molten" build --target wasm "$compiler/examples/flight.mol" -o "$out/fly/lib" > /dev/null || fail "wasm build flight"
same "flight.wasm from JS against TS" "$(node "$here/flight-wasm.mjs" "$out/fly/lib")" "$ts"

# Each planted change has to move the replay, or the replay proves nothing.
mkdir -p "$out/plant"
plant() {
  rm -rf "$out/plant/src" "$out/plant/gen"; mkdir -p "$out/plant/src" "$out/plant/gen"
  cp "$compiler"/examples/*.mol "$out/plant/src/"; cp -R "$compiler/examples/vectors" "$out/plant/src/vectors"
  sed -i '' "$2" "$out/plant/src/flight.mol"
  cmp -s "$out/plant/src/flight.mol" "$compiler/examples/flight.mol" && { fail "plant $1 changed nothing"; return; }
  "$molten" build --target cpp "$out/plant/src/ship.mol" -o "$out/plant/gen" --partial > /dev/null 2>&1 || fail "build plant $1"
  clang++ $flags -I"$out/plant/gen" -I"$out/fly" -I"$here/.." "$here/flight_compare.cpp" -o "$out/plant/run" || fail "compile plant $1"
  got="$("$out/plant/run" "$out/fly/flight-replay.bin" | cut -d' ' -f1)"
  if [ "$got" != "$ts" ]; then pass "planted $1 moves the replay"; else fail "planted $1 survived the replay"; fi
}
plant "assist gain" 's/ASSIST_GAIN: f64 = 2.5/ASSIST_GAIN: f64 = 2.6/'
plant "cruise floor" 's/CRUISE_FLOOR: f64 = 150000/CRUISE_FLOOR: f64 = 151000/'
plant "landing" 's/let stopped = low and closing < 0/let stopped = low and closing < -1/'
plant "sector size" 's/SECTOR: f64 = 16777216/SECTOR: f64 = 8388608/'
plant "mass lock floor" 's/let asked = hands.cruise and cap == inf/let asked = hands.cruise/'

# Not silent: without --partial these must fail, and write nothing.
mkdir -p "$out/strict"
if "$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/strict" > /dev/null; then fail "a build with unlowered pieces succeeded"; else pass "unlowered pieces fail a plain build"; fi
if [ -z "$(ls -A "$out/strict")" ]; then pass "the failed build wrote nothing"; else fail "the failed build wrote files"; fi

echo
if [ "$fails" -eq 0 ]; then echo "evidence passed"; else echo "$fails evidence check(s) failed"; fi
exit "$fails"
