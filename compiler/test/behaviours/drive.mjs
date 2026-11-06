// The same input vocabulary as native.cpp, against the generated TS Play reader.
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { createInterface } from 'node:readline'

const G = await import(pathToFileURL(join(process.argv[2], 'game.ts')).href)
const M = await import(pathToFileURL(join(process.argv[2], 'molten.js')).href)
let game = M.new_game(G.game, 7)
for await (const line of createInterface({ input: process.stdin })) {
  if (line === 'schema') console.log(JSON.stringify(G.behaviour_schema()))
  else if (line === 'snapshot') console.log(M.game_snapshot(game))
  else if (line === 'tick') M.one_frame(game, [])
  else if (line.startsWith('level ')) console.log('level:' + G.level_set(readFileSync(line.slice(6), 'utf8')))
  else if (line.startsWith('reload ')) {
    const why = G.level_set(readFileSync(line.slice(7), 'utf8'))
    console.log('reload:' + why)
    if (why === '') game = M.new_game(G.game, 7)
  } else if (line === 'tune') { G.game.do_send(game.w, 'tune', { to: 17, value: { power: 7 } }); G.game.settle(game.w) }
}
