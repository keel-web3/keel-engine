#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav, here the app's report, and NAME.png of the last frame.
# Plays on a running emulator: KEEL_ANDROID_SERIAL, or the only one. A debug APK (KEEL_APK_DEBUG=1) carries the validation layer: it starts
# with the layer on, and what the layer says is counted. A release APK has no layer, so it starts without one: Android's gpu_debug_layers
# setting would name a layer the app can't find, and Vulkan wouldn't start. The settings are cleared after either.
set -eu
apk=$1; out=$2; name=$3; frames=$4
adb=${ANDROID_HOME:-$HOME/Library/Android/sdk}/platform-tools/adb
serial=${KEEL_ANDROID_SERIAL:-$("$adb" devices | sed -n 's/^\(emulator-[0-9]*\)[[:space:]]*device$/\1/p' | head -1)}
[ -n "$serial" ] || { echo "no emulator is running" >&2; exit 1; }
a() { "$adb" -s "$serial" "$@"; }
package=io.keel.engine.game
a install -r "$apk" > /dev/null
clear_layers() { for key in enable_gpu_debug_layers gpu_debug_app gpu_debug_layers; do a shell settings delete global $key > /dev/null; done; }
layer=no
unzip -l "$apk" | grep -q 'libVkLayer_khronos_validation\.so' && layer=yes
if [ "$layer" = yes ]; then
  a shell settings put global enable_gpu_debug_layers 1
  a shell settings put global gpu_debug_app $package
  a shell settings put global gpu_debug_layers VK_LAYER_KHRONOS_validation
else
  clear_layers
fi
a shell am force-stop $package
files=/sdcard/Android/data/$package/files
a shell "rm -f $files/report.json $files/frame-*.png"
a logcat -c
a shell am start -n $package/io.keel.engine.KeelActivity --es args "'--replay --frames $frames --shots $frames ${KEEL_ANDROID_ARGS:-}'" > /dev/null
tries=0
until a shell "test -f $files/report.json"; do
  tries=$((tries + 1))
  [ "$tries" -lt "${KEEL_ANDROID_WAIT:-1200}" ] || { a logcat -d | tail -40 >&2; clear_layers; echo "the app wrote no report" >&2; exit 1; }
  sleep 1
done
sleep 1
a pull "$files/report.json" "$out/$name.sav" > /dev/null
# Every picture the run kept, and the last frame's under the contract's name.
for shot in $(a shell "ls $files" | tr -d '\r' | grep '^frame-'); do a pull "$files/$shot" "$out/$name-$shot" > /dev/null; done
if [ -f "$out/$name-frame-$frames.png" ]; then cp "$out/$name-frame-$frames.png" "$out/$name.png"; fi
a logcat -d > "$out/$name.logcat"
clear_layers
echo "$layer" > "$out/$name.layer"
# The layer's own tag, and the loader's line that it was there to speak.
grep -c 'VALIDATION' "$out/$name.logcat" > "$out/$name.validation" || true
[ "$layer" = no ] || grep -q 'Loaded layer VK_LAYER_KHRONOS_validation' "$out/$name.logcat" || { echo "the validation layer didn't load" >&2; exit 1; }
