#!/bin/sh
# A pack's builder: keel-build-job@1 in, built.json out. This one compiles the cut for the host, where a real pack calls an SDK.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dir=$(node -e "console.log(JSON.parse(require('fs').readFileSync(process.argv[1],'utf8')).dir)" "$1")
mkdir -p "$dir/host"
cp "$dir/game.c" "$dir/replay.h" "$dir/host/"
cp "$here/../gbc_host/rt.h" "$here/../gbc_host/main.c" "$dir/host/"
# With no replay, the pad would play, and a host has no pad: a fit only needs it to compile.
if grep -q MOLTEN_FRAMES "$dir/replay.h"; then
  (cd "$dir/host" && clang -std=c11 -w -fpack-struct=1 main.c -o run)
else
  printf '#define MOLTEN_FRAMES 1\n#define MOLTEN_STRIDE 1\n#define MOLTEN_INPUTS 0\nstatic const uint16_t replay_frames[] = {0};\nstatic const uint8_t replay_values[] = {0};\n' > "$dir/host/replay.h"
  (cd "$dir/host" && clang -std=c11 -w -fpack-struct=1 main.c -o run)
fi
size=$(wc -c < "$dir/host/run")
printf '{"artifact":"host/run","rom":%s,"ram":0}\n' "$size" > "$dir/built.json"
