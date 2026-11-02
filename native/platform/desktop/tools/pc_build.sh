#!/bin/sh
# The PC's half of a Windows build: sends the tree molten's desktop builder staged, builds it with MSVC there, and brings the .exe folder back.
# Usage: pc_build.sh TREE OUT_DIR PLATFORM TARGET     TREE holds pc.tgz; PLATFORM is desktop or steam. Leaves OUT_DIR/KEEL/.
# The builder runs this itself when it can reach the PC. When it can't (KEEL_PC=none), run it from a machine that can.
set -eu
tree=$1; out=$2; platform=$3; target=$4
pc=${KEEL_PC:-windows}
[ "$pc" = none ] && pc=windows
remote=${KEEL_PC_DIR:-work/keel-desktop}/$target
win=$(printf '%s' "$remote" | tr / '\\')
cat > "$tree/build.bat" <<BAT
@echo off
call "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul || exit /b 1
set W=%USERPROFILE%\\$win
cd /d %W% || exit /b 1
rmdir /s /q pub priv glue source sdl KEEL 2>nul
del /q replay.json ahead.inc KEEL.tgz 2>nul
tar xzf pc.tgz || exit /b 1
for %%f in (glue\\*.app.cpp) do set GLUE=%W%\\glue\\%%~nxf
set PRIV=
if exist priv\\plugin.json set PRIV=-DKEEL_PRIVATE_DIR=%W%\\priv
cmake -S pub\\native -B b -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DKEEL_BUILD_TESTS=OFF -DKEEL_BUILD_GPU=ON -DKEEL_APP_DESKTOP=ON -DKEEL_APP_GLUE=%GLUE% -DKEEL_APP_SOURCE=%W%\\source -DKEEL_APP_AHEAD_DIR=%W% -DKEEL_SDL_SOURCE=%W%\\sdl -DKEEL_DESKTOP_PLATFORM=$platform %PRIV% > configure.log 2>&1 || (type configure.log & exit /b 1)
cmake --build b --config Release --target keel_app -- /m:8 /v:m > build.log 2>&1 || (findstr /c:" error " build.log & exit /b 1)
mkdir KEEL
copy /y b\\platform\\desktop\\Release\\KEEL.exe KEEL\\ >nul || exit /b 1
if exist replay.json copy /y replay.json KEEL\\ >nul
tar czf KEEL.tgz KEEL
BAT
ssh -n -o ConnectTimeout=8 "$pc" "cmd /c if not exist %USERPROFILE%\\$win mkdir %USERPROFILE%\\$win"
scp -q "$tree/pc.tgz" "$tree/build.bat" "$pc:$remote/"
ssh -n "$pc" "cmd /c %USERPROFILE%\\$win\\build.bat"
mkdir -p "$out"
rm -rf "$out/KEEL"
scp -q "$pc:$remote/KEEL.tgz" "$tree/KEEL.tgz"
tar xzf "$tree/KEEL.tgz" -C "$out"
