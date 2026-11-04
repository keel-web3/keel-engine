// link_host.cpp's lines on the TS engine: `node drive.mjs DIR` plays the `molten build --target ts --play` build in DIR,
// taking level, g and d on stdin and answering as the C++ stand-in does, through game.ts's `level_set`.
import { createInterface } from 'node:readline'
import { pathToFileURL } from 'node:url'
import { join } from 'node:path'
import { readFileSync } from 'node:fs'

const dir = process.argv[2]
const G = await import(pathToFileURL(join(dir, 'game.ts')).href)
const M = await import(pathToFileURL(join(dir, 'molten.js')).href)
let g = M.new_game(G.game, 1)
let at = 0
let retune = false
for await (const line of createInterface({ input: process.stdin })) {
  const [kind, ...rest] = line.trim().split(/\s+/)
  if (kind === 'level') {
    let text = null
    try { text = readFileSync(rest.join(' '), 'utf8') } catch {}
    if (text === null) { console.log(`Refused the level: couldn't read ${rest.join(' ')}`); continue }
    const why = G.level_set(text)
    if (why === '') retune = true
    console.log(why === '' ? 'Took the level: it plays from tick 0 at the next g' : `Refused the level: ${why}`)
  } else if (kind === 'g') {
    const to = Number(rest[0])
    if (to < at || retune) { retune = false; g = M.new_game(G.game, 1); at = 0 }
    for (; at < to; at += 1) M.one_frame(g, [])
  } else if (kind === 'd') {
    console.log(`tick ${at} ${M.digest_of(g)}`)
  }
}
