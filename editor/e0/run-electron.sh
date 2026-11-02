#!/bin/sh
# Builds what's missing, then opens the Electron + Weft test shell.
cd "$(dirname "$0")" || exit 1
[ -x build/viewport/keel-e0-viewport ] || node setup.mjs viewport || exit 1
[ -f electron/dist/index.html ] && [ -f build/electron/e0_present.node ] || node setup.mjs electron || exit 1
cd electron && exec npx electron .
