// Verify shared setup dispatch and atomic sidecar publication without compiling cores.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdtempSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
const setup=resolve(process.argv[2]), root=mkdtempSync(join(tmpdir(),'keel-t05-setup-'))
try {
 const fixture=join(root,'setup.mjs'),source=join(root,'source'); copyFileSync(setup,fixture);copyFileSync(join(dirname(setup),'xenia-wsl-core.mjs'),join(root,'xenia-wsl-core.mjs'));mkdirSync(source)
 for (const family of ['pcsx2','xemu']) {
  const dir=join(root,family);mkdirSync(dir)
  writeFileSync(join(dir,'setup.py'),`import json,pathlib,sys\np=pathlib.Path(sys.argv[2])\nif '${family}'=='pcsx2':\n p.mkdir(); (p/'resources').mkdir(); (p/'resources'/'asset').write_text('asset'); (p/'receipt.json').write_text('receipt'); (p/'pcsx2-gsrunner').write_text('core')\nelse:\n p.write_text('core'); pathlib.Path(str(p)+'.json').write_text('receipt')\nprint(json.dumps({'schema':'keel-${family}-capture@1','ok':True}))\n`)
  const output=join(root,family+'-out'),env={...process.env,KEEL_CAPTURE_ONLY_ENV:'1',[`KEEL_CAPTURE_${family.toUpperCase()}_SOURCE`]:source}
  const p=spawnSync(process.execPath,[fixture,family,output],{env,encoding:'utf8'}); assert.equal(p.status,0,p.stdout+p.stderr);assert.equal(JSON.parse(p.stdout).version,`keel-${family}-capture@1`)
  assert.equal(readFileSync(output,'utf8'),'core');assert.equal(readFileSync(family==='pcsx2'?output+'.bundle/receipt.json':output+'.json','utf8'),'receipt')
  const q=spawnSync(process.execPath,[fixture,family,output],{env,encoding:'utf8'});assert.notEqual(q.status,0);assert.match(JSON.parse(q.stdout).errors[0],/output exists/);assert.equal(readFileSync(output,'utf8'),'core')
 }
 console.log('T05 setup dispatch, sidecars and collision refusal pass (synthetic build)')
} finally {rmSync(root,{recursive:true,force:true})}
