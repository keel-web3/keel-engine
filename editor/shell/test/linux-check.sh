#!/bin/sh
# Under a window manager: the main window must get the desktop's own frame, then the suite runs. [private]
mkdir -p /work/out
openbox & wm=$!
sleep 1
rm -rf /tmp/title && mkdir -p /tmp/title && cp -R ../fixtures/orbit-run /tmp/title/orbit-run
KEEL_USER_DATA=/tmp/title/data KEEL_PROJECT=/tmp/title/orbit-run npx electron . --no-sandbox & shell=$!
sleep 12
for id in $(xprop -root _NET_CLIENT_LIST | sed 's/.*# //; s/,//g'); do
  echo "window $id: $(xprop -id "$id" WM_NAME) $(xprop -id "$id" _NET_FRAME_EXTENTS)"
done | tee /work/out/title-bar.txt
import -window root /work/out/linux-shell.png
kill $shell; sleep 2
npx playwright test --reporter=line --timeout=60000 --global-timeout=900000 2>&1 | tail -60 > /work/out/suite.txt
kill $wm
