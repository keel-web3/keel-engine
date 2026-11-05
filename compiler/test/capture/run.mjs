// CLI contract regression. MOLTEN_CAPTURE_TEST_HOST is only a stub, not native proof.
import { strict as assert } from 'node:assert';
import { mkdtempSync, rmSync, readFileSync, readdirSync, writeFileSync, mkdirSync, copyFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { spawnSync } from 'node:child_process';
import { inflateSync } from 'node:zlib';
const [molten, entry] = process.argv.slice(2).map(x => resolve(x));
const dir=mkdtempSync(join(tmpdir(),'capture test '));
const oldTmp=process.env.TMPDIR, scope=join(dir,'scoped tmp'); mkdirSync(scope); process.env.TMPDIR=scope;
const stub=resolve('compiler/test/capture/stub.mjs');
const call=(...args)=>{ const p=spawnSync(molten,args,{encoding:'utf8',env:{...process.env,MOLTEN_CAPTURE_TEST_HOST:process.env.MOLTEN_CAPTURE_TEST_HOST ?? stub}}); let json; try { json=JSON.parse(p.stdout); } catch { throw Error(`not one JSON object: ${p.stdout}\n${p.stderr}`); } return {p,json}; };
try {
 const project=join(dir,'project space'); mkdirSync(project); copyFileSync(entry,join(project,'game.mol')); writeFileSync(join(project,'molten.json'),JSON.stringify({schema:'molten-project@2',name:'fixture',entry:'game.mol'}));
 const output=join(dir,'output space'), tape=join(dir,'input tape.json'); writeFileSync(tape,JSON.stringify({schema:'molten-replay@1',seed:9,frames:20,inputs:[]}));
 writeFileSync(join(project,'game.replay.json'),JSON.stringify({schema:'molten-replay@1',seed:77,frames:20,inputs:[{frame:0,set:'input.pad',value:1},{frame:2,set:'input.pad',value:2}]}));
 let r=call('shot',project,'--at','5,0,2','--size','4x3','--exact','--seed','9','--tape',tape,'-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.deepEqual(r.json.frames.map(x=>x.tick),[0,2,5]);
 const scratch=readFileSync(join(output,'stub-scratch.txt'),'utf8'); assert.ok(scratch.startsWith(scope+'/molten-capture-')); assert.ok(!readdirSync(scope).some(x=>x.startsWith('molten-capture-')));
 const req=JSON.parse(readFileSync(join(output,'stub-request.json'))); assert.equal(req.entry,join(project,'game.mol')); assert.equal(req.tape,tape); assert.equal(req.seed,9); assert.deepEqual(req.at,[0,2,5]); assert.equal(req.exact,true);
 assert.deepEqual(req.testGeneratedStart.inputs,[{frame:0,set:'input.pad',value:1}]);
 r=call('shot',project,'--size','4x3','-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); const fresh=JSON.parse(readFileSync(join(output,'stub-request.json'))); assert.equal('seed' in fresh,false); assert.deepEqual(fresh.testGeneratedStart.inputs,req.testGeneratedStart.inputs);
 r=call('record',entry,'--from','2','--to','8','--every','2','--fps','25','--size','4x3','--input',tape,'-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.deepEqual(r.json.frames.map(x=>x.tick),[2,4,6,8]); assert.equal(JSON.parse(readFileSync(join(output,'stub-request.json'))).input,tape); assert.equal('seed' in JSON.parse(readFileSync(join(output,'stub-request.json'))),false);
 const bytes=readFileSync(r.json.clip), streams=[]; let i=8, current, count=0;
 while(i<bytes.length) { const n=bytes.readUInt32BE(i), type=bytes.toString('ascii',i+4,i+8), b=bytes.subarray(i+8,i+8+n); if(type==='acTL') assert.equal(b.readUInt32BE(0),4); if(type==='fcTL') { assert.equal(b.readUInt16BE(20),1); assert.equal(b.readUInt16BE(22),25); current=[]; streams.push(current); count++; } if(type==='IDAT') current.push(b); if(type==='fdAT') current.push(b.subarray(4)); i+=n+12; }
 assert.equal(count,4); assert.deepEqual(streams.map(s=>inflateSync(Buffer.concat(s))[1]),[2,4,6,8]);
 const first=Buffer.from(bytes); r=call('record',entry,'--from','2','--to','8','--every','2','--fps','25','--size','4x3','--input',tape,'-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.deepEqual(readFileSync(r.json.clip),first);
 rmSync(join(output,'record.apng')); mkdirSync(join(output,'record.apng')); r=call('record',entry,'--to','1','--size','4x3','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.match(r.json.errors[0],/replace APNG/); assert.ok(!readdirSync(output).some(x=>x.startsWith('.molten-apng-'))); rmSync(join(output,'record.apng'),{recursive:true});
 const glue=join(dir,'custom.app.cpp'); writeFileSync(glue,''); process.env.KEEL_APP_GLUE=glue; r=call('shot',entry,'-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.equal('seed' in JSON.parse(readFileSync(join(output,'stub-request.json'))),false); r=call('shot',entry,'--seed','7','-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); delete process.env.KEEL_APP_GLUE;
 r=call('shot',entry,'--input',tape,'--seed','9','-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); r=call('shot',entry,'--input',tape,'--seed','10','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.match(r.json.errors[0],/seeds differ/);
 for(const args of [['--at','1000001'],['--at','1,1'],['--at','-1'],['--size','0x1'],['--target','not-a-target'],['--target','ps1','--tape',tape],['--tape',tape,'--input',tape]]) { r=call('shot',entry,...args,'-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.ok,false); assert.equal(r.json.code,'MOL1501'); assert.ok(r.json.errors.length); }
 r=call('shot',entry,'--seed','4294967295','-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.equal(JSON.parse(readFileSync(join(output,'stub-request.json'))).seed,4294967295);
 r=call('shot',entry,'--seed','4294967296','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.code,'MOL1501'); assert.equal(r.json.stage,'input'); assert.match(r.json.errors[0],/4294967295/); assert.ok(r.json.diagnostics.some(d=>d.code==='MOL1501' && d.why && d.fix && d.span.line===1));
 r=call('shot',entry,'--at','1000000','--size','1x1','-o',output,'--json'); assert.equal(r.p.status,0,r.p.stderr); assert.equal(r.json.frames[0].tick,1000000);
 for (const option of ['--camera','--object','--tape']) { r=call('shot',entry,'--target','browser',option,option==='--tape'?tape:'Ship#0','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.code,'MOL1501'); assert.match(r.json.errors[0],option==='--tape'?/tape/:/camera and object/); }
 r=call('shot',entry,'--target','web','--exact','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.target,'web'); assert.equal(r.json.code,'MOL1501');
 r=call('shot',entry,'--target','ps1','--tape',tape,'-o',output,'--json'); assert.equal(r.json.target,'ps1'); assert.equal(r.json.schema,'molten-capture@1');
 for(const args of [['--to','1000001'],['--from','4','--to','2'],['--to','1001'],['--to','3','--every','0'],['--to','3','--fps','0']]) { r=call('record',entry,...args,'-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.ok,false); }
 const bad=join(dir,'bad.mol'); writeFileSync(bad,'module invalid\nstub const input.pad: u8\n');
 r=call('shot',bad,'--target','browser','-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.code,'MOL1501'); assert.equal(r.json.stage,'build'); assert.ok(r.json.diagnostics.some(d=>d.code==='MOL0209')); assert.ok(r.json.diagnostics.some(d=>d.code==='MOL1501'));
 const failedHost=join(dir,'failed-host'); writeFileSync(failedHost,`#!/bin/sh\nprintf '%s' '{"ok":false,"errors":["host detail"]}' > "$2"\nexit 1\n`,{mode:0o755}); process.env.MOLTEN_CAPTURE_TEST_HOST=failedHost;
 r=call('shot',entry,'-o',output,'--json'); assert.notEqual(r.p.status,0); assert.equal(r.json.code,'MOL1501'); assert.equal(r.json.stage,'host'); assert.equal(r.json.errors[0],'host detail'); assert.ok(r.json.diagnostics.some(d=>d.code==='MOL1501' && d.message==='host detail')); delete process.env.MOLTEN_CAPTURE_TEST_HOST;
 const fakeBin=join(dir,'fake tools'); mkdirSync(fakeBin); const fakeCmake=join(fakeBin,'cmake'), cmakeArgs=join(dir,'cmake args');
 writeFileSync(fakeCmake,`#!/bin/sh\nprintf '%s\n' "$@" > "$CAPTURE_CMAKE_ARGS"\nif [ "$1" = --build ]; then echo fake-build-failure >&2; exit 9; fi\nif [ "$CAPTURE_CMAKE_FAILURE" = configure ]; then echo fake-configure-failure >&2; exit 8; fi\nexit 0\n`,{mode:0o755});
 for (const stage of ['configure','build']) {
  const env={...process.env,PATH:fakeBin+':'+process.env.PATH,CAPTURE_CMAKE_ARGS:cmakeArgs,CAPTURE_CMAKE_FAILURE:stage}; delete env.MOLTEN_CAPTURE_TEST_HOST;
  const p=spawnSync(molten,['shot',entry,'-o',output,'--json'],{encoding:'utf8',env}); const j=JSON.parse(p.stdout);
  assert.notEqual(p.status,0); assert.equal(j.code,'MOL1501'); assert.equal(j.stage,'build'); assert.match(p.stderr,new RegExp('fake-'+stage+'-failure'));
  if(stage==='configure') { const args=readFileSync(cmakeArgs,'utf8'); assert.match(args,/^\-DCMAKE_BUILD_TYPE=Release$/m); assert.ok(args.includes(scope+'/molten-capture-')); }
  assert.ok(!readdirSync(scope).some(x=>x.startsWith('molten-capture-')));
 }
 const invalidTemp=join(dir,'missing-temp');
 { const env={...process.env,TMPDIR:invalidTemp,MOLTEN_CAPTURE_TEST_HOST:stub}; const p=spawnSync(molten,['shot',entry,'-o',output,'--json'],{encoding:'utf8',env}); const j=JSON.parse(p.stdout); assert.notEqual(p.status,0); assert.equal(j.code,'MOL1501'); assert.equal(j.stage,'build'); assert.match(j.errors[0],/temporary directory|capture build directory/); }
 console.log('capture CLI stub: passed (not native proof)');
} finally { if(oldTmp===undefined) delete process.env.TMPDIR; else process.env.TMPDIR=oldTmp; rmSync(dir,{recursive:true,force:true}); }
