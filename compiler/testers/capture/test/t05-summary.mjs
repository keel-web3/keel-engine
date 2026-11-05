// Exercise bounded structured stdout through the actual helper and dispatcher.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { runOwned } from '../owned-child.mjs'
const capture=resolve(process.argv[2]), root=mkdtempSync(join(tmpdir(),'keel-summary-'))
try {
 const long=join(root,'an-owned-scratch-directory-with-a-long-name-to-exercise-the-complete-result');mkdirSync(long)
 copyFileSync(join(capture,'run.mjs'),join(long,'run.mjs'));copyFileSync(join(capture,'owned-child.mjs'),join(long,'owned-child.mjs'));mkdirSync(join(long,'xemu'))
 writeFileSync(join(long,'xemu','run.py'),`import hashlib,json,pathlib,sys\nif sys.argv[1:]==['--keel-capture-version']:\n print('keel-xemu-capture@1');sys.exit(0)\nr=json.loads(pathlib.Path(sys.argv[1]).read_text());frames=[]\nfor t in r['at']:\n p=pathlib.Path(r['output'])/('frame-%s.ppm'%t);p.write_bytes(b'P6\\n1 1\\n255\\n\\x01\\x02\\x03');frames.append({'tick':t,'path':str(p),'width':1,'height':1})\nsys.stderr.write('diagnostic'*3000)\nresult=json.dumps({'schema':'keel-xemu-capture@1','ok':True,'rom':hashlib.sha256(pathlib.Path(r['rom']).read_bytes()).hexdigest(),'core':hashlib.sha256(pathlib.Path(r['tester']).read_bytes()).hexdigest(),'source':'fixture','tickDomain':'xemu-frontend-presentation','frames':frames,'errors':[]})\nassert len(result.encode()) > 8192\nprint(result)\n`)
 const entry=join(long,'entry'),rom=join(long,'rom'),tester=join(long,'tester'),scratch=join(long,'scratch');for(const p of [entry,rom,tester])writeFileSync(p,'fixture');mkdirSync(scratch)
 for(const count of [64,128]) {
  const request=join(long,`request-${count}.json`), summary=join(long,`summary-${count}.json`)
  writeFileSync(request,JSON.stringify({schema:'molten-capture-request@1',target:'xbox',exact:false,entry,rom,tester,scratch,output:join(long,`output-${count}`),at:Array.from({length:count},(_,i)=>i)}))
  const env={...process.env,KEEL_CAPTURE_XEMU_QEMU_IMG:entry,KEEL_CAPTURE_XEMU_BOOTROM:entry,KEEL_CAPTURE_XEMU_FLASHROM:entry,KEEL_CAPTURE_XEMU_DISK:entry}
  const p=spawnSync(process.execPath,[join(long,'run.mjs'),request,summary],{env,encoding:'utf8',timeout:30000})
  const result=JSON.parse(readFileSync(summary));assert.equal(p.status,0,JSON.stringify(result.errors));assert.equal(result.frames.length,count)
 }
 const large=await runOwned(process.execPath,['-e',`process.stderr.write('x'.repeat(30000));process.stdout.write(JSON.stringify({frames:Array.from({length:128},(_,i)=>({tick:i,path:'a'.repeat(200)}))}))`],10000,250,{stdoutLimit:1048576})
 assert.equal(large.status,0);assert.equal(JSON.parse(large.stdout).frames.length,128);assert(Buffer.byteLength(large.stdout)>8192);assert(Buffer.byteLength(large.stderr)<=8192)
 const overflow=await runOwned(process.execPath,['-e',`process.stdout.write('x'.repeat(20000));setInterval(()=>{},1000)`],10000,250,{stdoutLimit:10000})
 assert.equal(overflow.error,'structured stdout exceeds limit');assert(Buffer.byteLength(overflow.stderr)<=8192)
 console.log(`64/128-frame structured summaries, bounded diagnostics and overflow refusal pass (synthetic); direct stdout ${Buffer.byteLength(large.stdout)} bytes, stderr tail ${Buffer.byteLength(large.stderr)} bytes`)
} finally {rmSync(root,{recursive:true,force:true})}
