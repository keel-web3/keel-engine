#!/bin/sh
# Runs inside the Linux container: builds, checks the desktop's title bar, then runs the shell suite. Readback path, software Vulkan. [private]
cd /work/editor || exit 1
export KEEL_E0_NO_SANDBOX=1
cmake -S viewport -B viewport/build -DCMAKE_BUILD_TYPE=Release -DKEEL_SDL_SOURCE=/work/SDL3-3.4.0 >/dev/null && cmake --build viewport/build --target keel-viewport -j6 | tail -1
cmake -S core -B core/build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build core/build -j6 | tail -1
cd shell || exit 1
# Weft's compiler is Mac only so far, so this uses the dist/ built there.
npm pkg delete dependencies devDependencies.vite
npm install --no-audit --no-fund 2>&1 | tail -1
# The container needs --shm-size=1g, or the page can crash on a big table.
xvfb-run -a -s '-screen 0 1600x1000x24' sh test/linux-check.sh
echo LINUXDONE
