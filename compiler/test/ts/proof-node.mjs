// The proofs on Node, from a folder test/ts/gate.sh laid out. Usage: node proof-node.mjs FOLDER
import { readFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

const dir = resolve(process.argv[2])
const load = (name) => import(pathToFileURL(join(dir, name)).href)
const { default: M, Digest } = await load('molten.js')
const { flight, sweep, terrain, vectors } = await load('proof.js')
const [T, F, A] = [await load('terrain.js'), await load('flight.js'), await load('maths.js')]
const world = JSON.parse(readFileSync(join(dir, 'flight-replay.json'), 'utf8'))
const raw = readFileSync(join(dir, 'flight-replay.bin'))
const data = new Float64Array(raw.buffer.slice(raw.byteOffset, raw.byteOffset + raw.length))
console.log(JSON.stringify({ terrain: terrain(T), flight: flight(F, world, data, Digest), sweep: sweep(A, Digest), vectors: { maths: vectors(A, M), terrain: vectors(T, M) } }))
