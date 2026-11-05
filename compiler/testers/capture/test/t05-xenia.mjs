// Exercise the Windows D3D12 adapter with a real Molten XEX.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
const [root,runner,entry,rom,tester]=process.argv.slice(2).map(x=>resolve(x))
assert.equal(process.platform,'win32'); mkdirSync(root,{recursive:true}); const scratch=join(root,'scratch'); mkdirSync(scratch)
const hash=p=>createHash('sha256').update(readFileSync(p)).digest('hex')
function run(name,patch={},ok=true) {
 const request=join(root,name+'.json'),summary=join(root,name+'.summary.json')
 writeFileSync(request,JSON.stringify({schema:'molten-capture-request@1',target:'xbox360',exact:false,entry,rom,tester,scratch,output:join(root,name),at:[0,10,11],expectedSource:hash(entry),expectedRom:hash(rom),...patch}))
 const p=spawnSync(process.execPath,[runner,request,summary],{encoding:'utf8',timeout:180000});const result=JSON.parse(readFileSync(summary))
 assert.equal(p.status===0,ok,JSON.stringify(result.errors));assert.equal(result.ok,ok);assert.deepEqual(readdirSync(scratch),[]);return result
}
const result=run('real');assert.equal(result.tickDomain,'xenia-d3d12-guest-presentation');assert(result.frames.every(f=>f.width===1280&&f.height===720));assert(result.frames.every(f=>readFileSync(f.path).subarray(0,8).toString('hex')==='89504e470d0a1a0a'))
for(const [name,patch,reason] of [['exact',{exact:true},/exact/],['input',{input:'ignored'},/unsupported xenia request field/],['tape',{tape:'ignored'},/unsupported xenia request field/],['unknown',{other:1},/unsupported xenia request field/],['source',{expectedSource:'bad'},/source identity/],['rom',{expectedRom:'bad'},/ROM identity/]]) assert.match(run('bad-'+name,patch,false).errors[0],reason)
assert.match(run('real',{at:[0]},false).errors[0],/output already exists/)
console.log('Xenia real Molten frames, refusals, identity and cleanup pass')
