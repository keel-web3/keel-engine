// Asks the `--target wasm` builds of gun.mol and fleet.mol for parts, from JS, and prints what parts_compare prints.
// Usage: node show-wasm.mjs FOLDER gun|fleet
import { readFileSync } from 'node:fs'
import { join } from 'node:path'

const [folder, which] = process.argv.slice(2)
const { load } = await import(join(folder, `${which}.mjs`))
const m = await load(readFileSync(join(folder, `${which}.wasm`)))
const fnv = (bytes) => { let h = 0xcbf29ce484222325n; for (const b of bytes) { h ^= BigInt(b); h = (h * 0x100000001b3n) & 0xffffffffffffffffn } return h.toString(16).padStart(16, '0') }
const hex = (n) => n.toString(16).padStart(16, '0')
const line = (what, rows) => {
  const all = rows.flatMap((p) => [...new Uint8Array(p.art.buffer)])
  console.log(`${what} ${rows.length} ${fnv(all)}${rows.map((p) => ` ${p.path}:${p.number}:${p.parent}:${p.size}:${hex(p.digest)}`).join('')}`)
}
if (which === 'gun') line('gun', m.show_0())
else {
  for (let i = 0; i < 20; i += 1) {
    const seed = Math.imul(i + 1, 0x9e3779b1) >>> 0
    for (const role of [0, 1, 2]) line('every', m.show_0(seed, role))
    line('one-role', m.show_1(seed))
  }
  line('one-seed', m.show_2())
}
