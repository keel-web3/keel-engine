#!/bin/bash
# Runs on the PC: start PCSX2 on a screen of its own, wait for the report, take the screen, and stop both by their PIDs.
remote=$1; name=$2; limit=$3
home=/root/work/tools/ps2-tester-only
export HOME=$remote XDG_CONFIG_HOME=$remote/config XDG_DATA_HOME=$remote/data XDG_RUNTIME_DIR=$remote LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb
display=$((500 + $$ % 300))
Xvfb :$display -screen 0 640x448x24 > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display $home/pcsx2/squashfs-root/usr/bin/pcsx2-qt -nogui -fastboot -elf "$remote/game.elf" > "$remote/log" 2>&1 &
emu=$!
python3 -I "$remote/pine.py" "$remote/pcsx2.sock" "$remote/$name" "$limit" $emu
ok=$?
sleep 2
DISPLAY=:$display import -window root -depth 8 "$remote/$name.ppm"
kill $emu 2> /dev/null
sleep 1
kill -9 $emu 2> /dev/null
kill $screen 2> /dev/null
[ $ok = 0 ] || tail -n 20 "$remote/log"
exit $ok
