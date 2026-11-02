#!/bin/bash
# Runs on the PC: start Flycast on a screen of its own, wait for the report, take the screen, and stop both by their PIDs.
remote=$1; name=$2; limit=$3
export XDG_DATA_HOME=$remote/data XDG_CONFIG_HOME=$remote/config HOME=$remote LIBGL_ALWAYS_SOFTWARE=1 MOLTEN_OUT=$remote/$name
display=$((500 + $$ % 300))
Xvfb :$display -screen 0 640x480x24 > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display /root/work/tools/fg/flycast/build/flycast "$remote/game.elf" > "$remote/log" 2>&1 &
emu=$!
for i in $(seq 1 "$limit"); do
  [ -e "$MOLTEN_OUT.done" ] && break
  kill -0 $emu 2> /dev/null || break
  sleep 1
done
sleep 2
DISPLAY=:$display import -window root -depth 8 "$MOLTEN_OUT.ppm"
kill $emu 2> /dev/null
sleep 1
kill -9 $emu 2> /dev/null
kill $screen 2> /dev/null
[ -e "$MOLTEN_OUT.done" ] || tail -n 12 "$remote/log"
