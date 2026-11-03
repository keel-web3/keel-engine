#!/bin/sh
# Runs inside the Linux container: builds, then gate 9 (20 of 20) on both arms and the scripted gates. Readback path, software GL. [private]
cd /work || exit 1
export KEEL_E0_NO_SANDBOX=1
mkdir -p results/raw/linux
node -e "console.log(process.version)"
cmake -S viewport -B build/viewport -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/viewport -j8 | tail -1
cmake -S qt -B build/qt -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/qt -j8 | tail -1
(cd electron && npm install --no-audit --no-fund --install-links=false 2>&1 | tail -1)
QTEST="xvfb-run -a build/qt/keel-e0-qt-test"
qt=0; el=0
for i in $(seq 1 20); do
  QT_QPA_PLATFORM=xcb $QTEST >results/raw/linux/qt-run-$i.txt 2>&1 && qt=$((qt+1))
  (cd electron && xvfb-run -a npx playwright test >../results/raw/linux/electron-run-$i.txt 2>&1) && el=$((el+1))
done
echo "{\"qt_green\":$qt,\"electron_green\":$el,\"runs\":20}" | tee results/raw/linux/gate9.json
KEEL_E0_GATE=/work/results/raw/linux/qt-gates.json xvfb-run -a build/qt/keel-e0-qt
xvfb-run -a node gates/electron-gate.mjs /work/results/raw/linux/electron-gates.json
xvfb-run -a sh -c 'node gates/start-gate.mjs qt results/raw/linux/start-qt.json; node gates/start-gate.mjs electron results/raw/linux/start-electron.json'
