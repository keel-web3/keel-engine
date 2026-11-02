#!/bin/sh
# Tester contract: play.sh APP_FOLDER OUT_DIR NAME FRAMES. Sends the .exe folder to the PC and plays its built-in replay there, as fast as it
# goes, on the PC's own screen: ssh's session has no desktop, so a one-shot scheduled task runs it in the signed-in user's. Leaves
# OUT_DIR/NAME.sav (the done line), NAME.stats.json, NAME.png (the last frame, 1280 by 720), NAME.last-run.json and snapshots in
# OUT_DIR/NAME/. Saves go to a folder of the run's own. KEEL_PC and KEEL_PC_DIR as for the builder; KEEL_PACE=live as on the Mac.
set -eu
app=$1; out=$2; name=$3; frames=$4
pc=${KEEL_PC:-windows}
base=${KEEL_PC_DIR:-work/keel-desktop}
remote=$base/run-$name
win=$(printf '%s' "$remote" | tr / '\\')
task=keel-desktop-$name
step=${KEEL_SNAP_EVERY:-1800}
snaps=$(node -e "const f=+process.argv[1],s=+process.argv[2],a=[];for(let i=s;i<f;i+=s)a.push(i);a.push(f);console.log(a.join(','))" "$frames" "$step")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
COPYFILE_DISABLE=1 tar czf "$tmp/app.tgz" -C "$(dirname "$app")" "$(basename "$app")"
cat > "$tmp/run.bat" <<BAT
@echo off
set R=%USERPROFILE%\\$win
set KEEL_OUT=%R%\\out
set KEEL_SAVE_DIR=%R%\\saves
set KEEL_SNAPS=$snaps
set KEEL_SHOTS=$frames
set KEEL_QUIT=1
${KEEL_PACE:+set KEEL_PACE=$KEEL_PACE}
"%R%\\$(basename "$app")\\KEEL.exe" 2> "%R%\\stderr.txt"
> "%R%\\exit.txt" echo %errorlevel%
BAT
cat > "$tmp/start.bat" <<BAT
@echo off
set R=%USERPROFILE%\\$win
rmdir /s /q "%R%" 2>nul
mkdir "%R%"
BAT
ssh -o ConnectTimeout=8 "$pc" "cmd /c if not exist %USERPROFILE%\\$(printf '%s' "$base" | tr / '\\') mkdir %USERPROFILE%\\$(printf '%s' "$base" | tr / '\\')"
scp -q "$tmp/start.bat" "$pc:$base/start-$name.bat"
ssh "$pc" "cmd /c %USERPROFILE%\\$(printf '%s' "$base" | tr / '\\')\\start-$name.bat"
scp -q "$tmp/app.tgz" "$tmp/run.bat" "$pc:$remote/"
ssh "$pc" "tar xzf %USERPROFILE%\\$win\\app.tgz -C %USERPROFILE%\\$win"
ssh "$pc" "schtasks /create /tn $task /tr %USERPROFILE%\\$win\\run.bat /sc once /st 00:00 /it /f" >/dev/null 2>&1
ssh "$pc" "schtasks /run /tn $task" >/dev/null
waited=0
until ssh "$pc" "dir /b %USERPROFILE%\\$win\\exit.txt" >/dev/null 2>&1; do
  sleep 5
  waited=$((waited + 5))
  if [ "$waited" -gt "${KEEL_PC_WAIT:-900}" ]; then echo "no exit after $waited s" >&2; ssh "$pc" "schtasks /end /tn $task" >/dev/null 2>&1 || true; break; fi
done
ssh "$pc" "schtasks /delete /tn $task /f" >/dev/null 2>&1 || true
ssh "$pc" "tar czf %USERPROFILE%\\$win\\results.tgz -C %USERPROFILE%\\$win out stderr.txt exit.txt" >/dev/null 2>&1 || true
scp -q "$pc:$remote/results.tgz" "$tmp/" 2>/dev/null || true
mkdir -p "$tmp/r" "$out/$name"
rm -f "$out/$name"/snap-*.json
tar xzf "$tmp/results.tgz" -C "$tmp/r" 2>/dev/null || true
cp "$tmp/r/stderr.txt" "$out/$name.stderr.txt" 2>/dev/null || true
[ -f "$tmp/r/out/report.json" ] || { echo "no report; exit $(cat "$tmp/r/exit.txt" 2>/dev/null): $(cat "$tmp/r/stderr.txt" 2>/dev/null)" >&2; exit 1; }
cp "$tmp/r/out/report.json" "$out/$name.sav"
cp "$tmp/r/out/stats.json" "$out/$name.stats.json" 2>/dev/null || true
cp "$tmp/r/out/last-run.json" "$out/$name.last-run.json" 2>/dev/null || true
cp "$tmp/r/out/game-$frames.png" "$out/$name.png" 2>/dev/null || true
cp "$tmp/r/out"/snap-*.json "$out/$name/" 2>/dev/null || true
echo "exit $(cat "$tmp/r/exit.txt")"
