#!/bin/bash
# Runs on the PC: start Azahar on a screen of its own, wait for the report to stop growing, and stop both by their PIDs.
remote=$1; limit=$2
export XDG_DATA_HOME=$remote/data XDG_CONFIG_HOME=$remote/config HOME=$remote QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1
display=$((200 + $$ % 300))
Xvfb :$display -screen 0 1024x768x24 > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display /root/work/tools/fg/azahar/build/bin/Release/azahar "$remote/game.3dsx" > "$remote/log" 2>&1 &
emu=$!
report=$remote/data/azahar-emu/sdmc/molten.sav
for i in $(seq 1 "$limit"); do
  if [ -s "$report" ]; then
    sleep 2
    break
  fi
  kill -0 $emu 2> /dev/null || break
  sleep 1
done
kill $emu 2> /dev/null
sleep 1
kill -9 $emu 2> /dev/null
kill $screen 2> /dev/null
[ -s "$report" ] || tail -n 12 "$remote/log"
