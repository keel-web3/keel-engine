// A failed exclusive temp creation must leave the existing file intact.
import assert from 'node:assert/strict'
import { spawn, spawnSync } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'

const runner = resolve(process.argv[2])
const root = mkdtempSync(join(tmpdir(), 'capture-summary-'))
try {
  for (const forced of [false, true]) {
    const name = forced ? 'random' : 'pid', input = join(root, name + '.fifo'), summary = join(root, name + '.json')
    assert.equal(spawnSync('mkfifo', [input]).status, 0)
    const env = { ...process.env }
    if (forced) {
      const hook = join(root, 'random.cjs')
      writeFileSync(hook, "require('node:crypto').randomBytes=n=>Buffer.alloc(n,0x42);require('node:module').syncBuiltinESMExports()\n")
      env.NODE_OPTIONS = `--require="${hook}"`
    }
    const child = spawn(process.execPath, [runner, input, summary], { env, stdio: 'ignore' })
    const guard = `${summary}.${forced ? '42'.repeat(16) : child.pid}.tmp`
    writeFileSync(guard, 'other owner', { flag: 'wx' })
    writeFileSync(input, JSON.stringify({ schema: 'invalid' }))
    const code = await new Promise((resolve, reject) => { child.once('error', reject); child.once('close', resolve) })
    assert.notEqual(code, 0)
    assert.equal(readFileSync(guard, 'utf8'), 'other owner')
    if (forced) assert.equal(existsSync(summary), false)
    else assert.equal(JSON.parse(readFileSync(summary, 'utf8')).ok, false)
  }
  console.log('Summary PID and forced-random collisions preserve existing files')
} finally { rmSync(root, { recursive: true, force: true }) }
