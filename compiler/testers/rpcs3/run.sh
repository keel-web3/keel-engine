#!/bin/bash
# Runs on the PC: start RPCS3 on a screen of its own, wait for the report, take the screen, and stop both by their PIDs.
# RPCS3's folder, with the installed firmware and its settings, is install.sh's; a run adds only its game and caches.
remote=$1; name=$2; limit=$3
R=/root/work/tools/es/rpcs3
export HOME=$R/home XDG_CONFIG_HOME=$R/home/.config XDG_CACHE_HOME=$R/home/.cache XDG_RUNTIME_DIR=$remote
export LIBGL_ALWAYS_SOFTWARE=1
rm -f "$R/home/.cache/rpcs3/TTY.log"
display=$((600 + $$ % 300))
Xvfb :$display -screen 0 1280x720x24 +extension GLX > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display $R/squashfs-root/AppRun --no-gui "$remote/game.self" > "$remote/log" 2>&1 &
emu=$!
python3 -I "$remote/report.py" "$emu" "$remote/$name" "$limit" "$R/home/.cache/rpcs3/TTY.log"
ok=$?
sleep 2
DISPLAY=:$display import -window root -depth 8 "$remote/$name.ppm"
# AppRun starts RPCS3 as its child: note the child before stopping either.
kids=$(pgrep -P $emu 2> /dev/null)
kill $emu $kids 2> /dev/null
sleep 5
kill -9 $emu $kids 2> /dev/null
kill $screen 2> /dev/null
[ $ok = 0 ] || tail -n 30 "$R/home/.cache/rpcs3/RPCS3.log"
exit $ok
