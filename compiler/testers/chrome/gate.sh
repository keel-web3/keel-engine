#!/bin/sh
# The browser-native gate for one browser and renderer: the page plays the whole replay with its renderer on, takes a snapshot and a
# picture at each stop, and every line is held to the same source run natively (compare.mjs).
# Usage: gate.sh PAGE_DIR NATIVE_RUN REPLAY OUT_DIR NAME BROWSER GPU [STOPS]
#   NATIVE_RUN is the native program `MOLTEN_RUN_SOURCE` source builds to (clang++ -O1 -ffp-contract=off game.cpp); GPU webgl2 or webgpu.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
page=$1; native=$2; replay=$3; out=$4; name=$5; browser=$6; gpu=$7
stops=${8:-$(node -e "const r = JSON.parse(require('fs').readFileSync(process.argv[1], 'utf8')); console.log([...new Set([...(r.expect ?? []).map((e) => e.frame), r.frames])].sort((a, b) => a - b).join(','))" "$replay")}
mkdir -p "$out"
"$native" "$replay" $(echo "$stops" | tr ',' ' ') > "$out/native-$name.txt"
node "$here/play.mjs" "$page" "$out" "$name" "stops=$stops&gpu=$gpu" "$browser"
node "$here/compare.mjs" "$out/$name.json" "$out/native-$name.txt"
