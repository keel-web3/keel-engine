// M16: the TS side of bits_host.cpp. `node bits.mjs DIR N`: DIR is a --target ts build.
import { pathToFileURL } from 'node:url'
import { join } from 'node:path'

const [dir, ticks = '600'] = process.argv.slice(2)
const M = await import(pathToFileURL(join(dir, 'molten.js')).href)
const { game, cameras } = await import(pathToFileURL(join(dir, 'game.ts')).href)
const g = M.new_game(game, 1)
let out = '0 ' + cameras.bits(g.w) + '\n'
for (let t = 1; t <= Number(ticks); t += 1) {
  M.one_frame(g, [])
  out += t + ' ' + cameras.bits(g.w) + '\n'
}
process.stdout.write(out)
