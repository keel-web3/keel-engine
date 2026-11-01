// Runs a built module's check() in WASM and prints what native's check prints. Usage: node wasm-check.mjs PATH_WITHOUT_EXTENSION
import { readFileSync } from 'node:fs'
import { pathToFileURL } from 'node:url'
const path = process.argv[2]
const { load } = await import(pathToFileURL(`${path}.mjs`).href)
const m = await load(readFileSync(`${path}.wasm`))
const r = m.check()
console.log(`${r.report}${r.checks} checks, ${r.failures} failed`)
