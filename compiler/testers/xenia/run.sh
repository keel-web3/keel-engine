#!/bin/bash
# Runs in WSL on the PC: puts the run in a folder on the Windows side, starts run.ps1 there as a one-shot task in the
# signed-in user's session (ssh's own session has no desktop), waits for it, and brings the results back. The task is
# deleted and the Windows folder removed whatever happens. run.sh DIR NAME SECONDS
dir=$1; name=$2; limit=$3
cd /mnt/c
profile=$(cmd.exe /c 'echo %USERPROFILE%' 2> /dev/null | tr -d '\r')
win=$(wslpath -u "$profile")/work/xenia-run/$(basename "$dir")
task=keel-xenia-$(basename "$dir")
mkdir -p "$win"
cleanup() {
  schtasks.exe /delete /tn "$task" /f > /dev/null 2>&1
  rm -rf "$win"
}
trap cleanup EXIT
cp "$dir/game.xex" "$dir/run.ps1" "$win/"
w=$(wslpath -w "$win")
printf '@powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%s\\run.ps1" -Dir "%s" -Limit %s\r\n' "$w" "$w" "$limit" > "$win/go.bat"
schtasks.exe /create /tn "$task" /tr "$w\\go.bat" /sc once /st 00:00 /it /f > /dev/null 2>&1
schtasks.exe /run /tn "$task" > /dev/null
waited=0
until [ -f "$win/done.txt" ]; do
  sleep 2
  waited=$((waited + 2))
  if [ $waited -gt $((limit + 120)) ]; then echo "no finish after $waited s"; break; fi
done
cat "$win/done.txt" 2> /dev/null
cp "$win/report.sav" "$dir/$name.sav" 2> /dev/null
cp "$win/shot.png" "$dir/$name.png" 2> /dev/null
cp "$win/xenia.log" "$dir/$name.log" 2> /dev/null
cp "$win/screen.png" "$dir/$name.screen.png" 2> /dev/null
[ -s "$dir/$name.sav" ] || { echo "no report"; grep -E "keel:|rror|XEX|xex" "$win/xenia.log" 2> /dev/null | tail -n 30; exit 1; }
