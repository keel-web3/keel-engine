#!/bin/bash
# Runs on the PC: start xemu on a screen of its own, wait for the report, take the screen, and stop both by their PIDs.
remote=$1; name=$2; limit=$3
home=/root/work/tools/xbox-tester-only
export HOME=$remote XDG_RUNTIME_DIR=$remote LIBGL_ALWAYS_SOFTWARE=1 SDL_AUDIODRIVER=dummy
cp "$home/files/hdd.qcow2" "$remote/hdd.qcow2"
cat > "$remote/xemu.toml" <<EOF
[general]
show_welcome = false
skip_boot_anim = true
[general.updates]
check = false
[display.window]
fullscreen_on_startup = true
startup_size = '640x480'
[display.ui]
show_menubar = false
show_notifications = false
fit = 'stretch'
[sys.files]
bootrom_path = '$home/files/mcpx.bin'
flashrom_path = '$home/files/flash.bin'
hdd_path = '$remote/hdd.qcow2'
dvd_path = '$remote/game.iso'
EOF
display=$((500 + $$ % 300))
Xvfb :$display -screen 0 640x480x24 +extension GLX > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display $home/xemu/squashfs-root/usr/bin/xemu -config_path "$remote/xemu.toml" -monitor "unix:$remote/mon,server,nowait" > "$remote/log" 2>&1 &
emu=$!
python3 -I "$remote/report.py" "$remote/mon" "$remote/$name" "$limit" $emu
ok=$?
sleep 2
DISPLAY=:$display import -window root -depth 8 "$remote/$name.ppm"
kill $emu 2> /dev/null
sleep 1
kill -9 $emu 2> /dev/null
kill $screen 2> /dev/null
[ $ok = 0 ] || tail -n 20 "$remote/log"
exit $ok
