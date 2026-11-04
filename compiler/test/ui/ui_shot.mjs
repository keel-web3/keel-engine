// The UI layer's pixels from TS: ui_shot.cpp's twin, run beside a game's `molten build --target browser` files.
// Usage: node ui_shot.mjs DIR OUT.rgba W H [W H ...] -- [INPUT ...]
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

const [dir, out, ...rest] = process.argv.slice(2)
const cut = rest.indexOf('--')
const nums = (cut < 0 ? rest : rest.slice(0, cut)).map(Number)
const inputs = cut < 0 ? [] : rest.slice(cut + 1)
const { ui } = await import(pathToFileURL(join(dir, 'molten.js')).href)
const { game } = await import(pathToFileURL(join(dir, 'game.js')).href)
const w = game.world()
game.start(w)
const layer = new ui.Layer()
game.draw_ui(w, layer)
for (const input of inputs) {
  layer.route(ui.input_of(input))
  game.draw_ui(w, layer)
}
for (let t = 0; t < 600; t += 1) layer.tick()
game.draw_ui(w, layer)
const parts = []
for (let k = 0; k + 1 < nums.length; k += 2) {
  const img = ui.image(nums[k], nums[k + 1])
  layer.draw(img)
  parts.push(img.px)
}
for (const s of layer.screens) {
  if (s.target === ui.ON_SCREEN) continue
  const img = layer.draw_panel(s.name, 240)
  if (img) parts.push(img.px)
}
writeFileSync(out, Buffer.concat(parts.map((p) => Buffer.from(p.buffer, p.byteOffset, p.byteLength))))
console.log(layer.elements_json() + '\n' + layer.doc_json())
