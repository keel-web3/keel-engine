import assert from 'node:assert/strict'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { runOwned } from '../owned-child.mjs'
const dir = mkdtempSync(join(tmpdir(), 'keel-child-'))
try {
  const file = join(dir, 'child.mjs'), pid = join(dir, 'pid')
  writeFileSync(file, `import {writeFileSync} from 'node:fs'; process.on('SIGTERM',()=>{}); writeFileSync(${JSON.stringify(pid)},String(process.pid)); setInterval(()=>{},1000);`)
  const result = await runOwned(process.execPath, [file], 1000, 300)
  assert.equal(result.error, 'capture timed out')
  const child = Number(readFileSync(pid, 'utf8'))
  assert.throws(() => process.kill(child, 0), { code: 'ESRCH' }, 'timed-out child still exists')
  const ok = await runOwned(process.execPath, ['-e', 'process.exit(7)'], 5000, 300)
  assert.equal(ok.status, 7)
  console.log('owned child timeout, SIGKILL and exit status pass')
} finally { rmSync(dir, { recursive: true, force: true }) }
