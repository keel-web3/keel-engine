#!/bin/sh
# Opens the KEEL Editor shell. Builds what's missing.
cd "$(dirname "$0")" || exit 1
[ -x e0/build/viewport/keel-e0-viewport ] || node e0/setup.mjs viewport || exit 1
[ -f e0/build/electron/e0_present.node ] || node e0/setup.mjs electron || exit 1
[ -x core/build/keel-core ] || { cmake -S core -B core/build -DCMAKE_BUILD_TYPE=Release && cmake --build core/build -j4; } || exit 1
[ -d shell/node_modules ] || (cd shell && npm install --no-audit --no-fund) || exit 1
cd shell || exit 1
[ -f dist/index.html ] || npx vite build || exit 1
exec npx electron .
