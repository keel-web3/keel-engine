#!/bin/bash
# Runs on the PC: start Cemu on a screen of its own, with settings of its own, wait for the report, take the screen, and
# stop both by their PIDs.
remote=$1; name=$2; limit=$3
export HOME=$remote XDG_RUNTIME_DIR=$remote XDG_CONFIG_HOME=$remote/.config XDG_DATA_HOME=$remote/.local/share XDG_CACHE_HOME=$remote/.cache
export LIBGL_ALWAYS_SOFTWARE=1 SDL_AUDIODRIVER=dummy
mkdir -p "$remote/.config/Cemu"
# A settings file skips the first-run window. OpenGL, no overlay or notices, so the screen is only the game's TV picture.
cat > "$remote/.config/Cemu/settings.xml" <<X
<?xml version="1.0" encoding="UTF-8"?>
<content>
    <logflag>0</logflag>
    <mlc_path>$remote/mlc01</mlc_path>
    <check_update>false</check_update>
    <use_discord_presence>false</use_discord_presence>
    <fullscreen>true</fullscreen>
    <gp_download>true</gp_download>
    <vk_warning>true</vk_warning>
    <play_boot_sound>false</play_boot_sound>
    <Graphic>
        <api>0</api>
        <VSync>0</VSync>
        <Overlay><Position>0</Position></Overlay>
        <Notification><Position>0</Position></Notification>
    </Graphic>
</content>
X
display=$((600 + $$ % 300))
Xvfb :$display -screen 0 1280x720x24 +extension GLX > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:$display /root/work/tools/es/cemu/squashfs-root/AppRun -f -g "$remote/game.rpx" > "$remote/log" 2>&1 &
emu=$!
python3 -I "$remote/report.py" "$emu" "$remote/$name" "$limit"
ok=$?
sleep 2
DISPLAY=:$display import -window root -depth 8 "$remote/$name.ppm"
kill $emu 2> /dev/null
sleep 1
kill -9 $emu 2> /dev/null
kill $screen 2> /dev/null
[ $ok = 0 ] || tail -n 20 "$remote/.local/share/Cemu/log.txt"
exit $ok
