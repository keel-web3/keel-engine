#!/bin/sh
# Every Mac gate that needs a real window. Takes about 12 minutes. Windows open without taking focus. [private]
cd "$(dirname "$0")/.." || exit 1
out=results/raw/mac; mkdir -p $out
uptime | tee $out/load-before.txt
node gates/start-gate.mjs qt $out/start-qt.json
node gates/start-gate.mjs electron $out/start-electron.json
KEEL_E0_GATE=$PWD/$out/qt-gates.json KEEL_E0_NOFOCUS=1 build/qt/keel-e0-qt
node gates/electron-gate.mjs $PWD/$out/electron-gates.json
gates/mac-latency.sh $out 120
sleep 2
# Gate 2: five idle minutes, then the whole process tree
sum() { # root pid: rss in MB of it and its descendants, viewport apart
  ps -axo pid=,ppid=,rss=,comm= | node -e "
    const rows=require('fs').readFileSync(0,'utf8').trim().split('\n').map(l=>{const m=l.trim().split(/\s+/);return{pid:+m[0],ppid:+m[1],rss:+m[2],comm:m.slice(3).join(' ')}})
    const keep=new Set([$1]);for(let c=0;c<6;c++)for(const r of rows)if(keep.has(r.ppid))keep.add(r.pid)
    let shell=0,vp=0;for(const r of rows)if(keep.has(r.pid))(r.comm.includes('keel-e0-viewport')?vp+=r.rss:shell+=r.rss)
    console.log(JSON.stringify({shell_mb:Math.round(shell/1024),viewport_mb:Math.round(vp/1024)}))"
}
KEEL_E0_NOFOCUS=1 build/qt/keel-e0-qt & qt=$!
(cd electron && KEEL_E0_NOFOCUS=1 exec npx electron .) &
sleep 300
el=$(pgrep -f 'Electron.app/Contents/MacOS/Electron \.' | head -1)
sum $qt | tee $out/memory-qt.json
sum $el | tee $out/memory-electron.json
kill $qt $el
uptime | tee $out/load-after.txt
echo ALLDONE
