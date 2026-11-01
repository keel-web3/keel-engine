// What planet_compare must print, from the real height.ts.
import { heightAt } from './height.ts'
const SEED = 0x51f2, RADIUS = 6371000, CELLS = 16
const along = (n) => (n + 0.5) / CELLS * 2 - 1
const cube = (f, u, v) => [[1, u, v], [-1, u, v], [u, 1, v], [u, -1, v], [u, v, 1], [u, v, -1]][f]
const out = []
for (let f = 0; f < 6; f += 1) {
  for (let j = 0; j < CELLS; j += 1) {
    for (let i = 0; i < CELLS; i += 1) {
      const u = along(i), v = along(j), l = Math.sqrt(u * u + v * v + 1), [x, y, z] = cube(f, u, v)
      out.push(heightAt(x / l, y / l, z / l, RADIUS, SEED))
    }
  }
}
let h = 0xcbf29ce484222325n
for (const b of new Uint8Array(new Float32Array(out).buffer)) { h ^= BigInt(b); h = (h * 0x100000001b3n) & 0xffffffffffffffffn }
console.log(`6 ${out.length} ${h.toString(16).padStart(16, '0')}`)
