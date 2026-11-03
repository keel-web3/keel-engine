#!/bin/sh
# Gate 13: what would ship. [private]
cd "$(dirname "$0")/.." || exit 1
echo "## Electron arm: packages bundled into the renderer"
node -e "
for (const n of ['weft','@weft/warp','@weft/ui-core']) { const p=require('./electron/node_modules/'+n+'/package.json'); console.log(n, p.license) }
const e=require('./electron/node_modules/electron/package.json'); console.log('electron', e.version, e.license)
"
grep -l -i 'gnu general public' electron/node_modules/electron/dist/LICENSE* 2>/dev/null
echo "## Qt arm: libraries the binary links"
otool -L build/qt/keel-e0-qt | awk 'NR>1{print $1}' | grep -v -E '^/(usr/lib|System)' 
echo "## Viewport"
otool -L build/viewport/keel-e0-viewport | awk 'NR>1{print $1}' | grep -v -E '^/(usr/lib|System)'
