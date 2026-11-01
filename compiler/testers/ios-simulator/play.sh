#!/bin/sh
# Tester contract: play.sh APP OUT_DIR NAME FRAMES. Plays the app's built-in replay on the iOS Simulator, as fast as it goes.
# Leaves OUT_DIR/NAME.sav (the done line), NAME.stats.json, NAME.png (the last frame, 1280 by 720), and snapshots in OUT_DIR/NAME/.
# KEEL_IOS_DEVICE names a Simulator. Without one, this makes and keeps one called keel-ios-gate.
set -eu
app=$1; out=$2; name=$3; frames=$4
id=io.onkeel.game
device=${KEEL_IOS_DEVICE:-}
if [ -z "$device" ]; then
  device=$(xcrun simctl list devices available | sed -n 's/^ *keel-ios-gate (\([0-9A-F-]*\)).*/\1/p' | head -1)
  [ -n "$device" ] || device=$(xcrun simctl create keel-ios-gate com.apple.CoreSimulator.SimDeviceType.iPhone-17-Pro)
fi
xcrun simctl boot "$device" 2>/dev/null || true
xcrun simctl bootstatus "$device" -b >/dev/null
xcrun simctl uninstall "$device" $id 2>/dev/null || true
xcrun simctl install "$device" "$app"
step=${KEEL_SNAP_EVERY:-1800}
snaps=$(node -e "const f=+process.argv[1],s=+process.argv[2],a=[];for(let i=s;i<f;i+=s)a.push(i);a.push(f);console.log(a.join(','))" "$frames" "$step")
SIMCTL_CHILD_KEEL_SNAPS=$snaps SIMCTL_CHILD_KEEL_SHOTS=$frames SIMCTL_CHILD_KEEL_QUIT=1 xcrun simctl launch "$device" $id >/dev/null
data=$(xcrun simctl get_app_container "$device" $id data)
waited=0
until [ -f "$data/Documents/report.json" ]; do
  sleep 1
  waited=$((waited + 1))
  if [ "$waited" -gt "${KEEL_IOS_WAIT:-600}" ]; then echo "no report after $waited s" >&2; exit 1; fi
done
sleep 1
mkdir -p "$out/$name"
cp "$data/Documents/report.json" "$out/$name.sav"
cp "$data/Documents/stats.json" "$out/$name.stats.json" 2>/dev/null || true
cp "$data/Documents/game-$frames.png" "$out/$name.png" 2>/dev/null || true
cp "$data"/Documents/snap-*.json "$out/$name/" 2>/dev/null || true
xcrun simctl terminate "$device" $id 2>/dev/null || true
