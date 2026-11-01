// The same digest from the game's real height.ts. Usage: node compare.mjs <path to height.ts>
import { pathToFileURL } from 'node:url'
const { heightAt } = await import(pathToFileURL(process.argv[2]).href)
let digest = 0xcbf29ce484222325n, r = 12345
const next = () => { r = (Math.imul(r, 1664525) + 1013904223) >>> 0; return (r >>> 8) / 16777216 * 2 - 1 }
const view = new DataView(new ArrayBuffer(8))
for (let i = 0; i < 20000; i += 1) {
  const x = next(), y = next(), z = next(), l = Math.sqrt(x * x + y * y + z * z)
  view.setFloat64(0, heightAt(x / l, y / l, z / l, 6371000, r), true)
  digest = ((digest ^ view.getBigUint64(0, true)) * 0x100000001b3n) & 0xffffffffffffffffn
}
console.log(digest.toString(16).padStart(16, '0'))
