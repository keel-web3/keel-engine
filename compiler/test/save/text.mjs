// molten-save@1 text from TS, as text.cpp: `node text.mjs DIR N` or `node text.mjs DIR load FILE`. DIR is a `--target browser` build.
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

const [dir, what, file] = process.argv.slice(2)
const M = await import(pathToFileURL(join(dir, 'molten.js')).href)
const { game } = await import(pathToFileURL(join(dir, 'game.js')).href)
const g = M.new_game(game, 1)
if (what === 'load') {
  if (!M.load_text(g, readFileSync(file, 'utf8'))) { console.log('refused'); process.exit(0) }
} else {
  for (let n = 0; n < Number(what); n += 1) M.one_frame(g, [])
}
console.log(M.save_text(g))
