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
  // The launcher exits while its descendant keeps the captured stderr pipe open.
  const parent = join(dir, 'parent.mjs'), descendant = join(dir, 'descendant')
  for (const mode of ['exit', 'term']) {
    writeFileSync(parent, `import {spawn} from 'node:child_process'; import {writeFileSync} from 'node:fs';
const child=spawn(process.execPath,['-e','process.on("SIGTERM",()=>{});setInterval(()=>{},1000)'],{stdio:['ignore','ignore','inherit']});
writeFileSync(${JSON.stringify(descendant)},String(child.pid));
${mode === 'exit' ? 'setTimeout(()=>process.exit(0),100)' : 'process.on("SIGTERM",()=>process.exit(0));setInterval(()=>{},1000)'};`)
    const result = await runOwned(process.execPath, [parent], mode === 'exit' ? 3000 : 500, 300)
    assert.equal(result.status, 0)
    assert.equal(result.error, mode === 'exit' ? undefined : 'capture timed out')
    const orphan = Number(readFileSync(descendant, 'utf8'))
    for (let i=0; i<100; i++) {
      try { process.kill(orphan, 0) } catch { break }
      await new Promise(resolve => setTimeout(resolve, 20))
    }
    assert.throws(() => process.kill(orphan, 0), { code: 'ESRCH' }, 'descendant outlived its launcher')
  }
  console.log('owned child timeout, SIGKILL and exit status pass')
} finally { rmSync(dir, { recursive: true, force: true }) }
