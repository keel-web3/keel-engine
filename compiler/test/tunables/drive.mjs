// link_host.cpp's lines on the TS engine: `node drive.mjs DIR` plays the `molten build --target ts --play` build in DIR,
// taking v, g, d and w on stdin and answering as the C++ stand-in does. The TS hosts have no editor link yet; this proves
// game.ts's `tune` and `retune` are the same as C++'s.
import { createInterface } from 'node:readline'
import { pathToFileURL } from 'node:url'
import { join } from 'node:path'

const dir = process.argv[2]
const G = await import(pathToFileURL(join(dir, 'game.ts')).href)
const M = await import(pathToFileURL(join(dir, 'molten.js')).href)
let g = M.new_game(G.game, 1)
let at = 0
let retune = false
let played = ''
const restart = () => {
  G.retune()
  played = G.tunings()
  retune = false
  g = M.new_game(G.game, 1)
  at = 0
}
for await (const line of createInterface({ input: process.stdin })) {
  const [kind, name, value] = line.trim().split(/\s+/)
  if (kind === 'v') {
    const r = G.tune(name, value ?? '')
    if (r.ok) retune = true
    console.log(r.said)
  } else if (kind === 'g') {
    const to = Number(name)
    if (to < at || retune) restart()
    for (; at < to; at += 1) M.one_frame(g, [])
  } else if (kind === 'd') {
    console.log(`tick ${at} ${M.digest_of(g)}`)
  } else if (kind === 'w') {
    for (const t of played.split('\n').filter(Boolean)) console.log(`v ${t}`)
    if (played) console.log('proof false')
  }
}
