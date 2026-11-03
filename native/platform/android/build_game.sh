#!/bin/sh
# A Molten game to an APK: harvest its shader text on this machine, compile that ahead, then build. `molten build --target android` runs this.
# Usage: build_game.sh GAME_FILE GAME_DIR SOURCE_DIR OUT_DIR [REPLAY]   GAME_DIR is where the game file's headers are: its host folder
# KEEL_APK_BUILD keeps the native trees somewhere that outlives OUT_DIR, so one more build costs seconds.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
game=$1; entry_dir=$2; source=$3; out=$4; replay=${5:-}
build=${KEEL_APK_BUILD:-$out/apk}
mkdir -p "$build/harvested" "$build/assets"
# The game's file says what it links: // keel-link: a b c
libs=$(sed -n 's,^// keel-link: ,,p' "$game" | tr ' ' ';')
: "${ANDROID_HOME:=$HOME/Library/Android/sdk}"
cmake=$ANDROID_HOME/cmake/3.31.6/bin/cmake
"$cmake" -S "$here" -B "$build/host" -G Ninja -DCMAKE_MAKE_PROGRAM="$(dirname "$cmake")/ninja" -DCMAKE_BUILD_TYPE=Release \
  -DKEEL_ANDROID_APP=harvest -DKEEL_ANDROID_GAME="$game" -DKEEL_GAME_SOURCE="$source" -DKEEL_GAME_INCLUDES="$entry_dir" -DKEEL_GAME_LIBS="$libs" \
  -DKEEL_PRIVATE_DIR="${KEEL_PRIVATE_DIR:-}" > "$build/host.log"
"$cmake" --build "$build/host" --target keel_harvest >> "$build/host.log"
"$build/host/keel_harvest" "$build/harvested"
node "$here/tools/text_shaders.mjs" "$build/harvested" "$build/text_shaders.inc"
if [ -n "$replay" ]; then cp "$replay" "$build/assets/replay.json"; else rm -f "${build:?}/assets/replay.json"; fi
KEEL_ANDROID_GAME=$game KEEL_GAME_SOURCE=$source KEEL_GAME_INCLUDES=$entry_dir KEEL_GAME_LIBS=$libs KEEL_TEXT_SHADERS=$build/text_shaders.inc KEEL_APK_ASSETS=$build/assets \
  sh "$here/build_apk.sh" "$build/app" game
cp "$build/app/game.apk" "$out/game.apk"
