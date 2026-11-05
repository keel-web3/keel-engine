// Verify the WSL alias preserves the real selected core and rejects stale receipts.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const setup=resolve(process.argv[2]), stage=resolve(process.env.KEEL_CAPTURE_XENIA_WINDOWS_STAGE)
const root=mkdtempSync(join(stage,'keel-alias-test-'))
const digest=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
const wsl=(flag,path)=>{const p=spawnSync('wslpath',[flag,path],{encoding:'utf8'});assert.equal(p.status,0,p.stderr);return p.stdout.trim()}
try {
 const real=wsl('-u',process.env.KEEL_CAPTURE_XENIA_WINDOWS_CORE),before=digest(real),output=join(root,'xenia_capture')
 function call(name,env={}) {const p=spawnSync(process.execPath,[setup,'xenia',join(root,name)],{env:{...process.env,...env},encoding:'utf8',timeout:30000});return {p,result:JSON.parse(p.stdout)}}
 const success=call('xenia_capture');assert.equal(success.p.status,0,success.p.stdout);assert.equal(success.result.route,'xenia-wsl-alias');assert.equal(digest(output),before);assert.deepEqual(readFileSync(output+'.json'),readFileSync(real+'.json'))
 const collision=call('xenia_capture');assert.notEqual(collision.p.status,0);assert.match(collision.result.errors[0],/output exists/);assert.equal(digest(output),before)
 const fixture=join(root,'fixture.exe');copyFileSync(real,fixture);copyFileSync(real+'.json',fixture+'.json')
 const receipt=JSON.parse(readFileSync(fixture+'.json'));receipt.sha256='0'.repeat(64);writeFileSync(fixture+'.json',JSON.stringify(receipt))
 const bad=call('bad',{KEEL_CAPTURE_XENIA_WINDOWS_CORE:wsl('-w',fixture)});assert.notEqual(bad.p.status,0);assert.match(bad.result.errors[0],/does not match/)
 writeFileSync(fixture+'.json',' '.repeat(65537));const oversized=call('oversized',{KEEL_CAPTURE_XENIA_WINDOWS_CORE:wsl('-w',fixture)});assert.notEqual(oversized.p.status,0);assert.match(oversized.result.errors[0],/receipt exceeds limit/)
 const absent={...process.env};for(const name of ['CORE','NODE','PYTHON','STAGE'])delete absent[`KEEL_CAPTURE_XENIA_WINDOWS_${name}`]
 const p=spawnSync(process.execPath,[setup,'xenia',join(root,'not-opted-in')],{env:absent,encoding:'utf8'});assert.notEqual(p.status,0);assert.match(JSON.parse(p.stdout).errors[0],/requires Windows/)
 const partial=spawnSync(process.execPath,[setup,'xenia',join(root,'partial')],{env:{...absent,KEEL_CAPTURE_XENIA_WINDOWS_CORE:process.env.KEEL_CAPTURE_XENIA_WINDOWS_CORE},encoding:'utf8'});assert.notEqual(partial.status,0);assert.match(JSON.parse(partial.stdout).errors[0],/KEEL_CAPTURE_XENIA_WINDOWS_NODE/)
 assert.equal(digest(real),before);console.log('WSL Xenia alias core/receipt identity, collision, mismatch and default refusal pass')
} finally {rmSync(root,{recursive:true,force:true})}
