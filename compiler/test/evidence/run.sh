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
edit() { sed "$1" "$2" > "$2.tmp" && mv "$2.tmp" "$2"; }

rm -rf "$out"
mkdir -p "$out/gen" "$out/gen2" "$out/n1" "$out/n2" "$out/w1" "$out/w2" "$out/other"

# Compiler output: two builds, one of them from a different folder and a different copy of the source.
"$molten" build --target cpp "$compiler/examples/terrain.mol" -o "$out/gen" > /dev/null || fail "build terrain without --partial"
"$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/gen" --partial --keep-all > /dev/null || fail "build ship"
cp "$compiler"/examples/*.mol "$compiler"/examples/crate.bin "$out/other/"
cp -R "$compiler/examples/vectors" "$out/other/vectors"
(cd "$out/other" && "$molten" build --target cpp terrain.mol -o ../gen2 > /dev/null && "$molten" build --target cpp ship.mol -o ../gen2 --partial --keep-all > /dev/null) || fail "second build"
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
edit 's/{ 0.52 }/{ 0.53 }/' "$out/planted/terrain.mol"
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
same "every always line holds over the whole replay" "$(echo "$line" | sed 's/.*always-failed //')" "0"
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
  edit "$2" "$out/plant/src/flight.mol"
  cmp -s "$out/plant/src/flight.mol" "$compiler/examples/flight.mol" && { fail "plant $1 changed nothing"; return; }
  "$molten" build --target cpp "$out/plant/src/ship.mol" -o "$out/plant/gen" --partial --keep-all > /dev/null 2>&1 || fail "build plant $1"
  clang++ $flags -I"$out/plant/gen" -I"$out/fly" -I"$here/.." "$here/flight_compare.cpp" -o "$out/plant/run" || fail "compile plant $1"
  got="$("$out/plant/run" "$out/fly/flight-replay.bin" | cut -d' ' -f1)"
  if [ "$got" != "$ts" ]; then pass "planted $1 moves the replay"; else fail "planted $1 survived the replay"; fi
}
plant "assist gain" 's/ASSIST_GAIN: f64 = 2.5/ASSIST_GAIN: f64 = 2.6/'
plant "cruise floor" 's/CRUISE_FLOOR: f64 = 150000/CRUISE_FLOOR: f64 = 151000/'
plant "landing" 's/let stopped = low and closing < 0/let stopped = low and closing < -1/'
plant "sector size" 's/SECTOR: f64 = 16777216/SECTOR: f64 = 8388608/'
plant "mass lock floor" 's/let asked = hands.cruise and cap == inf/let asked = hands.cruise/'

# Each law has to fail when what it states is broken, or the zero above proves nothing.
law_plant() {
  rm -rf "$out/plant/src" "$out/plant/gen"; mkdir -p "$out/plant/src" "$out/plant/gen"
  cp "$compiler"/examples/*.mol "$out/plant/src/"; cp -R "$compiler/examples/vectors" "$out/plant/src/vectors"
  edit "$2" "$out/plant/src/flight.mol"
  cmp -s "$out/plant/src/flight.mol" "$compiler/examples/flight.mol" && { fail "plant $1 changed nothing"; return; }
  "$molten" build --target cpp "$out/plant/src/ship.mol" -o "$out/plant/gen" --partial --keep-all > /dev/null 2>&1 || fail "build plant $1"
  clang++ $flags -I"$out/plant/gen" -I"$out/fly" -I"$here/.." "$here/flight_compare.cpp" -o "$out/plant/run" || fail "compile plant $1"
  got="$("$out/plant/run" "$out/fly/flight-replay.bin" | sed 's/.*always-failed //')"
  if [ "$got" != "0" ]; then pass "planted $1 breaks the law, $got times"; else fail "planted $1 broke no law"; fi
}
law_plant "cruise outruns its limit" 's/let next = if eased > limit { limit } else { eased }/let next = eased/'
law_plant "a ship outruns the hard top" 's/let driven = held_to(.*$/let driven = drive.drift/'
law_plant "assist asks past its top" 's/clamp(hands.throttle + hands.surge, -0.25, 1) \* limit, -local.z/clamp(hands.throttle + hands.surge, -0.25, 1) * limit * 1.3, -local.z/'

# Parts: one gun alone against the gun in the whole ship and the real generator, and everything the hierarchy can ask.
mkdir -p "$out/parts/gun" "$out/parts/gun2" "$out/parts/fleet" "$out/parts/w"
"$molten" build --target cpp "$compiler/examples/gun.mol" -o "$out/parts/gun" > /dev/null || fail "build gun, with nothing left unlowered"
(cd "$out/other" && "$molten" build --target cpp gun.mol -o ../parts/gun2 > /dev/null) || fail "build gun, twice"
for f in gun.hpp hull.hpp ships.hpp gun.module.json ship.parts.json ships.module.json shared.json; do
  same "$f byte-identical across builds" "$(hash "$out/parts/gun/$f")" "$(hash "$out/parts/gun2/$f")"
done
"$molten" build --target cpp "$compiler/examples/fleet.mol" -o "$out/parts/fleet" > /dev/null || fail "build fleet, with nothing left unlowered"
clang++ $flags -DGUN -I"$out/parts/gun" "$here/parts_compare.cpp" -o "$out/parts/gun.run" || fail "gun compile"
clang++ $flags -I"$out/parts/fleet" "$here/parts_compare.cpp" -o "$out/parts/fleet.run" || fail "fleet compile"
node --experimental-strip-types --no-warnings "$here/parts-expected.mjs" gun > "$out/parts/gun.ts"
node --experimental-strip-types --no-warnings "$here/parts-expected.mjs" > "$out/parts/fleet.ts"
"$out/parts/gun.run" > "$out/parts/gun.native"
"$out/parts/fleet.run" > "$out/parts/fleet.native"
same "gun alone against TS, native" "$(hash "$out/parts/gun.native")" "$(hash "$out/parts/gun.ts")"
same "the hierarchy against TS, native, $(wc -l < "$out/parts/fleet.ts" | tr -d ' ') lines" "$(hash "$out/parts/fleet.native")" "$(hash "$out/parts/fleet.ts")"
(cd "$out/parts/w" && emcc $flags -DGUN -I"$out/parts/gun" "$here/parts_compare.cpp" -o gun.cjs && emcc $flags -I"$out/parts/fleet" "$here/parts_compare.cpp" -o fleet.cjs) || fail "parts emcc"
same "gun alone against TS, wasm" "$(node "$out/parts/w/gun.cjs" | shasum -a 256 | cut -d' ' -f1)" "$(hash "$out/parts/gun.ts")"
same "the hierarchy against TS, wasm" "$(node "$out/parts/w/fleet.cjs" | shasum -a 256 | cut -d' ' -f1)" "$(hash "$out/parts/fleet.ts")"
# The same parts, asked for from JS through the wasm build's own show exports.
"$molten" build --target wasm "$compiler/examples/gun.mol" -o "$out/parts/wg" > /dev/null || fail "build gun wasm"
"$molten" build --target wasm "$compiler/examples/fleet.mol" -o "$out/parts/wf" > /dev/null || fail "build fleet wasm"
same "show_0 of the gun, wasm export against TS" "$(node "$here/show-wasm.mjs" "$out/parts/wg" gun)" "$(cat "$out/parts/gun.ts")"
same "show exports with arguments open, against TS" "$(node "$here/show-wasm.mjs" "$out/parts/wf" fleet | shasum -a 256 | cut -d' ' -f1)" "$(grep -E '^(every|one-role|one-seed)' "$out/parts/fleet.ts" | shasum -a 256 | cut -d' ' -f1)"
whole="$(grep -E '^one-seed|^every' "$out/parts/fleet.ts" | grep -c 'gun\[0\]')"
if [ "$whole" -gt 0 ]; then pass "whole ships hold gun[0] ($whole lines)"; else fail "no whole ship has a gun"; fi
for other in hull_aft hull_mid wing_of nacelle_of fin_of pod_of bridge_of; do
  if grep -q "$other" "$out/parts/gun/"*.hpp; then fail "gun build holds $other"; fi
done
if [ "$(grep -c 'part_' "$out/parts/gun/hull.hpp")" -le 3 ]; then pass "gun build holds one part's code"; else fail "gun build holds other parts"; fi
gun="$(cut -d' ' -f3 "$out/parts/gun.ts")"
cli="$("$molten" parts ship "$compiler/examples/ship.mol" --seed 7 --role fighter --json)"
if echo "$cli" | grep -q "\"path\":\"gun\[0\]\".*\"digest\":\"$gun\""; then pass "molten parts gives that gun's digest"; else fail "molten parts: $gun not found"; fi

# Hits: the same blows on real ships, against the real damage model, and lost parts down the real parent tree.
mkdir -p "$out/hits"
"$molten" build --target cpp "$compiler/examples/wreck.mol" -o "$out/hits" > /dev/null || fail "build wreck, with nothing left unlowered"
clang++ $flags -I"$out/hits" "$here/hits_compare.cpp" -o "$out/hits/run" || fail "hits compile"
(cd "$out/hits" && emcc $flags -I. "$here/hits_compare.cpp" -o hits.cjs) || fail "hits emcc"
node --experimental-strip-types --no-warnings "$here/hits-expected.mjs" > "$out/hits/ts"
"$out/hits/run" > "$out/hits/native"
node "$out/hits/hits.cjs" > "$out/hits/wasm"
same "hits against TS, native" "$(head -2 "$out/hits/native")" "$(cat "$out/hits/ts")"
same "hits against TS, wasm" "$(head -2 "$out/hits/wasm")" "$(cat "$out/hits/ts")"
same "two hulls: one pointer, wear on its own row, art untouched" "$(tail -1 "$out/hits/native")" "shared 1 1 0 1"
same "the same in wasm" "$(tail -1 "$out/hits/wasm")" "shared 1 1 0 1"

# Each planted change has to move the hits, or the hits prove nothing.
hit_plant() {
  rm -rf "$out/plant/src" "$out/plant/gen"; mkdir -p "$out/plant/src" "$out/plant/gen"
  cp "$compiler"/examples/*.mol "$compiler"/examples/crate.bin "$out/plant/src/"; cp -R "$compiler/examples/vectors" "$out/plant/src/vectors"
  edit "$2" "$out/plant/src/damage.mol"
  cmp -s "$out/plant/src/damage.mol" "$compiler/examples/damage.mol" && { fail "plant $1 changed nothing"; return; }
  "$molten" build --target cpp "$out/plant/src/wreck.mol" -o "$out/plant/gen" > /dev/null 2>&1 || fail "build plant $1"
  clang++ $flags -I"$out/plant/gen" "$here/hits_compare.cpp" -o "$out/plant/run" || fail "compile plant $1"
  if [ "$("$out/plant/run" | head -2)" != "$(cat "$out/hits/ts")" ]; then pass "planted $1 moves the hits"; else fail "planted $1 survived the hits"; fi
}
hit_plant "hang level" 's/HANG: f64 = 0.45/HANG: f64 = 0.46/'
hit_plant "off stays at the part" 's/let next = if m.parts\[i\].parent == part { lost(m, s, i) } else { s }/let next = s/'
hit_plant "blow counter" 's/s.blows + 1, s.dead/s.blows + 2, s.dead/'

# One planet from its seed, alone, and the same planet inside the game.
mkdir -p "$out/world/one" "$out/world/game"
"$molten" build --target cpp "$compiler/examples/one_planet.mol" -o "$out/world/one" > /dev/null || fail "build one planet"
"$molten" build --target cpp "$compiler/examples/game.mol" -o "$out/world/game" --partial > /dev/null 2>&1 || fail "build game"
if grep -lE 'universe|Ships|ShipRole|Bolt|flight' "$out/world/one/"*.hpp; then fail "the planet build holds game systems"; else pass "the planet build holds no universe, ship or flight"; fi
same "the planet build is these headers" "$(cd "$out/world/one" && ls *.hpp | tr '\n' ' ')" "molten.hpp one_planet.hpp terrain.hpp world.hpp "
planet="$(node --experimental-strip-types --no-warnings "$here/planet-expected.mjs")"
clang++ -std=c++20 -Os -ffp-contract=off -I"$out/world/one" "$here/planet_compare.cpp" -o "$out/world/one/run" || fail "planet compile"
clang++ $flags -DGAME -I"$out/world/game" "$here/planet_compare.cpp" -o "$out/world/game/run" || fail "game compile"
(cd "$out/world/one" && emcc -std=c++20 -Os -ffp-contract=off -I. "$here/planet_compare.cpp" -o planet.cjs) || fail "planet emcc"
same "one planet against height.ts, native" "$("$out/world/one/run")" "$planet"
same "one planet against height.ts, wasm" "$(node "$out/world/one/planet.cjs")" "$planet"
same "that planet inside the game" "$("$out/world/game/run")" "$planet"
pass "planet size: native $(wc -c < "$out/world/one/run" | tr -d ' ') bytes, wasm $(wc -c < "$out/world/one/planet.wasm" | tr -d ' ') bytes"

# One copy: two modules use one ship type.
mkdir -p "$out/copy/pair" "$out/copy/alpha"
"$molten" build --target cpp "$compiler/examples/pair.mol" -o "$out/copy/pair" > /dev/null || fail "build pair"
"$molten" build --target cpp "$compiler/examples/alpha.mol" -o "$out/copy/alpha" > /dev/null || fail "build alpha"
if grep -q '"space.ships", "users": 2' "$out/copy/pair/shared.json"; then pass "shared.json says two users of space.ships"; else fail "shared.json: $(cat "$out/copy/pair/shared.json")"; fi
clang++ $flags -DPAIR -I"$out/copy/pair" -c "$here/share_compare.cpp" -o "$out/copy/pair.o" || fail "pair compile"
clang++ $flags -I"$out/copy/alpha" -c "$here/share_compare.cpp" -o "$out/copy/alpha.o" || fail "alpha compile"
ships_in() { nm "$1" | c++filt | grep -c 'space::ships::' ; }
same "ships symbols, one user and two" "$(ships_in "$out/copy/alpha.o")" "$(ships_in "$out/copy/pair.o")"
a="$(wc -c < "$out/copy/alpha.o" | tr -d ' ')"; b="$(wc -c < "$out/copy/pair.o" | tr -d ' ')"
if [ "$((b - a))" -lt "$((a / 4))" ]; then pass "a second user adds $((b - a)) bytes to $a"; else fail "a second user adds $((b - a)) bytes to $a"; fi

# Paths, and a build holds only what its entry reaches.
mkdir -p "$out/paths"
cp "$compiler"/examples/*.mol "$compiler"/examples/crate.bin "$out/paths/"
cp -R "$compiler/examples/vectors" "$out/paths/vectors"
ask() {
  rm -rf "$out/paths/o"; mkdir -p "$out/paths/o"
  printf 'module space.q\n\nuse %s\nuse %s\n\nshow %s\n' "$1" "$(if [ "$1" = space.ship ]; then echo space.hull; else echo space.damage; fi)" "$2" > "$out/paths/q.mol"
  "$molten" build --target cpp "$out/paths/q.mol" -o "$out/paths/o" --partial > /dev/null 2>&1 || fail "build $2"
}
holds() { if grep -q "$2" "$out/paths/o/$1"; then pass "$3 holds $2"; else fail "$3 lacks $2"; fi; }
lacks() { if grep -q "$2" "$out/paths/o/$1"; then fail "$3 holds $2"; else pass "$3 has no $2"; fi; }
ask space.ship 'ship(seed: 7, role: fighter).art'
holds hull.hpp 'part_gun' 'ship .art'
ask space.ship 'ship(seed: 7, role: fighter).rule.cool'
holds ship.hpp 'inline void cool' 'ship .rule.cool'
lacks ship.hpp 'inline void fly' 'ship .rule.cool'
lacks hull.hpp 'part_gun' 'ship .rule.cool'
ask space.ship 'ship(seed: 7, role: fighter).var.heat'
holds ship.hpp 'std::vector<double> heat' 'ship .var.heat'
lacks ship.hpp 'std::vector<double> shield' 'ship .var.heat'
ask space.ship 'ship(seed: 7, role: fighter).gun[0].art'
holds hull.hpp 'part_gun' '.gun[0].art'
lacks hull.hpp 'part_wing' '.gun[0].art'
ask space.ship 'ship(seed: 7, role: fighter).gun[0].var.health'
holds q.hpp 'mol::Part' '.gun[0].var.health'
lacks hull.hpp 'part_wing' '.gun[0].var.health'
ask space.crate 'box(seed: 3).lid.rule.shed'
holds crate.hpp 'inline void shed' 'crate .lid.rule.shed'
lacks crate.hpp 'inline void settle' 'crate .lid.rule.shed'
lacks crate.hpp 'part_handle' 'crate .lid.rule.shed'
printf '#include "crate.hpp"\nint main() {}\n' > "$out/paths/o/compiles.cpp"
if clang++ $flags -fsyntax-only -I"$out/paths/o" "$out/paths/o/compiles.cpp"; then pass "a path to a rule that loses a part compiles alone"; else fail "a path to a rule that loses a part doesn't compile"; fi
ask space.crate 'box(seed: 3).lid.var.health'
lacks crate.hpp 'part_handle' 'crate .lid.var.health'
cat >> "$out/paths/world.mol" <<'PLANT'

fn planted_fn() -> i32 {
  return 1
}

recipe planted_recipe(seed: u32) {
  identity = seed
  level full = planted_fn()
}
PLANT
printf 'module space.planted\n\nfn planted_module() -> i32 {\n  return 2\n}\n' > "$out/paths/planted.mol"
printf 'module space.q\n\nuse space.world\nuse space.planted\n\nshow planet(seed: 0x51f2)\n' > "$out/paths/q.mol"
rm -rf "$out/paths/o"; mkdir -p "$out/paths/o"
"$molten" build --target cpp "$out/paths/q.mol" -o "$out/paths/o" > /dev/null 2>&1 || fail "build planted"
for plant in planted_fn planted_recipe planted_module; do lacks world.hpp "$plant" "a build"; done
if ls "$out/paths/o" | grep -q planted; then fail "the unused module left a file"; else pass "the unused module left no file"; fi
why="$("$molten" why 'ship(seed: 7, role: fighter).gun[0].art' "$compiler/examples/ship.mol")"
if echo "$why" | grep -q 'art_gun' && ! echo "$why" | grep -q 'art_wing'; then pass "molten why takes a path"; else fail "molten why: $why"; fi
if "$molten" why 'ship(seed: 7, role: fighter).anim.spin' "$compiler/examples/ship.mol" --json | grep -q MOL0601; then pass "molten why says .anim isn't lowered"; else fail "molten why .anim"; fi

# The whole ship, with no --partial: molten_world.hpp holds the tick, and the queue, every, spawn and end run in it.
mkdir -p "$out/game" "$out/game2"
"$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/game" > /dev/null || fail "ship.mol builds without --partial"
"$molten" build --target cpp "$compiler/examples/ship.mol" -o "$out/game2" > /dev/null || fail "ship.mol, twice"
same "molten_world.hpp byte-identical across builds" "$(hash "$out/game/molten_world.hpp")" "$(hash "$out/game2/molten_world.hpp")"
clang++ $flags -I"$out/game" -I"$compiler/examples" "$here/world_compare.cpp" -o "$out/game/run" || fail "world compile"
(cd "$out/game" && emcc $flags -I. -I"$compiler/examples" "$here/world_compare.cpp" -o world.cjs) || fail "world emcc"
"$out/game/run" > "$out/game/native"
node "$out/game/world.cjs" > "$out/game/wasm"
same "the world's asserts hold" "$(tail -1 "$out/game/native")" "world held"
same "deliver: key order, sent order, no row" "$(grep deliver "$out/game/native")" "deliver 12 14 21 3 "
same "the world's digest, native against wasm" "$(head -1 "$out/game/native")" "$(head -1 "$out/game/wasm")"
pass "world: $(head -1 "$out/game/native")"
world_plant() {
  rm -rf "$out/plant/src" "$out/plant/gen"; mkdir -p "$out/plant/src" "$out/plant/gen"
  cp "$compiler"/examples/*.mol "$compiler"/examples/crate.bin "$out/plant/src/"; cp -R "$compiler/examples/vectors" "$out/plant/src/vectors"
  edit "$2" "$out/plant/src/ship.mol"
  cmp -s "$out/plant/src/ship.mol" "$compiler/examples/ship.mol" && { fail "plant $1 changed nothing"; return; }
  "$molten" build --target cpp "$out/plant/src/ship.mol" -o "$out/plant/gen" > /dev/null 2>&1 || fail "build plant $1"
  clang++ $flags -I"$out/plant/gen" -I"$compiler/examples" "$here/world_compare.cpp" -o "$out/plant/run" || fail "compile plant $1"
  if [ "$("$out/plant/run" | tail -1)" != "world held" ]; then pass "planted $1 breaks the world"; else fail "planted $1 survived the world"; fi
}
world_plant "think every 7" 's/rule think every 6 when/rule think every 7 when/'
world_plant "a struck bolt stays" '/send struck.key hit/{n;d;}'
world_plant "fire spawns nothing" '/spawn Bolt {/d'

# A run file is the same world: the hand loop above, against what molten step plays, and against a WASM of that program.
run="$compiler/examples/six_ships.run.json"
"$molten" replay "$run" > "$out/game/replay" || fail "six ships replay"
same "a replay repeats, on this source" "$("$molten" replay "$run")" "$(cat "$out/game/replay")"
"$molten" snapshot --replay "$run" --json > "$out/game/snapshot.json"
node -e '
  const s = JSON.parse(require("fs").readFileSync(process.argv[1], "utf8"))
  const t = Object.fromEntries(s.tables.map((x) => [x.name, x]))
  const c = t.Ship.columns
  for (let r = 0; r < t.Ship.count; r += 1) console.log("row", r, c.flight[r].at[0], c.heat[r], c.shield[r])
  console.log("bolts", t.Bolt.count, "tick", s.tick)
' "$out/game/snapshot.json" > "$out/game/from-run"
grep -E '^(row|bolts) ' "$out/game/native" | node -e '
  for (const l of require("fs").readFileSync(0, "utf8").trim().split("\n")) console.log(l.split(" ").map((w) => (/^[-0-9.e+]+$/.test(w) ? String(Number(w)) : w)).join(" "))
' > "$out/game/from-hand"
same "molten replay against the hand loop, every ship, as bits" "$(cat "$out/game/from-run")" "$(cat "$out/game/from-hand")"
mkdir -p "$out/game/runsrc"
MOLTEN_RUN_SOURCE="$out/game/runsrc" "$molten" replay "$run" > /dev/null
(cd "$out/game/runsrc" && emcc $flags -I. -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8mb game.cpp -o game.cjs) || fail "run emcc"
node "$out/game/runsrc/game.cjs" "$run" 601 | grep '"schema"' > "$out/game/wasm-snap"
"$molten" snapshot --replay "$run" --json > "$out/game/native-snap"
same "the same run in WASM, same digest and tables" "$(hash "$out/game/wasm-snap")" "$(hash "$out/game/native-snap")"
pass "run: $(grep -o '"digest":"[0-9a-f]*"' "$out/game/wasm-snap" | head -1) in native and WASM"

# melt: Sprint 2's functions in Molten, under Sprint 2's own runner and suites.
if MOLTEN_BIN="$molten" node "$compiler/test/melt/prove.mjs" > "$out/melt.log" 2>&1; then
  pass "melt: $(tail -1 "$out/melt.log")"
else
  grep -E '^FAIL|Error' "$out/melt.log" | head -5
  fail "melt gate"
fi

# Not silent: without --partial these must fail, and write nothing.
mkdir -p "$out/strict"
if "$molten" build --target cpp "$compiler/test/each/unlowered.mol" -o "$out/strict" > /dev/null 2>&1; then fail "a build with unlowered pieces succeeded"; else pass "unlowered pieces fail a plain build"; fi
if [ -z "$(ls -A "$out/strict")" ]; then pass "the failed build wrote nothing"; else fail "the failed build wrote files"; fi

echo
if [ "$fails" -eq 0 ]; then echo "evidence passed"; else echo "$fails evidence check(s) failed"; fi
exit "$fails"
