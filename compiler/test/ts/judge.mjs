// Holds one engine's proofs to the native sweep and the digests. Usage: node judge.mjs NAME REPORT.json SWEEP TERRAIN FLIGHT
import { readFileSync } from 'node:fs'

const [name, file, sweep, terrain, flight] = process.argv.slice(2)
const got = JSON.parse(readFileSync(file, 'utf8'))
const lines = Object.fromEntries(readFileSync(sweep, 'utf8').trim().split('\n').filter((l) => !l.startsWith('fused')).map((l) => l.split(' ')))
const bad = []
if (got.terrain !== terrain) bad.push('terrain ' + got.terrain)
if (got.flight !== flight) bad.push('flight ' + got.flight)
for (const [k, v] of Object.entries(lines)) if (got.sweep[k] !== v) bad.push(k + ' ' + got.sweep[k] + ' wants ' + v)
for (const [k, v] of Object.entries(got.vectors)) if (v.failures !== 0 || v.checks === 0) bad.push(k + ' vectors ' + JSON.stringify(v))
if (got.wasm) bad.push('the page loaded WASM')
console.log((bad.length ? 'FAIL  ' : 'pass  ') + name + ': terrain ' + got.terrain + ', flight ' + got.flight + ', ' + Object.keys(lines).length + ' sweeps, vectors ' + Object.values(got.vectors).map((v) => v.checks).join('+') + (got.ms ? ', ' + Math.round(got.ms) + ' ms' : '') + (got.agent ? ', ' + got.agent : ''))
for (const b of bad) console.log('      ' + b)
process.exit(bad.length ? 1 : 0)
