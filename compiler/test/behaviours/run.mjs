// Focused runner: node compiler/test/behaviours/run.mjs --bin /absolute/molten --root /owned/scratch
import { mkdirSync } from 'node:fs'
import { resolve, dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import behaviours from './checks.mjs'
const args = process.argv.slice(2)
const option = (name) => args[args.indexOf(name) + 1]
if (!args.includes('--bin') || !args.includes('--root')) throw new Error('--bin and --root are required')
const here = resolve(dirname(fileURLToPath(import.meta.url)), '..')
const scratch = resolve(option('--root'))
mkdirSync(scratch, { recursive: true })
process.env.KEEL_ACTIVITY_DIR = join(scratch, 'activity')
let passed = 0, failed = 0
await behaviours({ bin: resolve(option('--bin')), scratch, compiler: resolve(here, '..'), here, check(name, condition, why = '') {
  if (condition) { passed++; console.log(`pass ${name}`) }
  else { failed++; console.log(`FAIL ${name}: ${why}`) }
} })
console.log(`${passed} passed, ${failed} failed`)
process.exitCode = failed ? 1 : 0
