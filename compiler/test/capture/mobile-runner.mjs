// Device lifecycle/transport harness. Fake simctl is not mobile rendering proof.
import { strict as assert } from 'node:assert'
import { spawn } from 'node:child_process'
import { existsSync, mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'

const runner = resolve(process.argv[2])
const root = mkdtempSync(join(tmpdir(), 'mobile owned test ')), bin = join(root, 'bin'), sandbox = join(root, 'app'), log = join(root, 'simctl.log'), created = join(root, 'created'), protectedDevice = join(root, 'protected')
mkdirSync(bin); mkdirSync(join(sandbox, 'Documents'), { recursive: true })
writeFileSync(protectedDevice, 'untouched')
const fake = join(bin, 'xcrun')
writeFileSync(fake, `#!/usr/bin/env node
const fs=require('node:fs'),path=require('node:path'); const a=process.argv.slice(2);fs.appendFileSync(process.env.MOBILE_FAKE_LOG,JSON.stringify(a)+'\\n');
const docs=path.join(process.env.MOBILE_FAKE_SANDBOX,'Documents'); const id='12345678-1234-1234-1234-123456789ABC';
if(a[1]==='list'&&a[2]==='runtimes')console.log(JSON.stringify({runtimes:[{platform:'iOS',isAvailable:true,identifier:'runtime',supportedDeviceTypes:[{name:'iPhone Fake',identifier:'type'}]}]}));
else if(a[1]==='create'){fs.writeFileSync(process.env.MOBILE_FAKE_CREATED,a[2]);console.log(process.env.MOBILE_FAKE_CREATE||id)}
else if(a[1]==='list'&&a[2]==='devices')console.log(JSON.stringify({devices:{runtime:[{name:fs.readFileSync(process.env.MOBILE_FAKE_CREATED,'utf8'),udid:id},{name:'protected',udid:'AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE'}]}}));
else if(['shutdown','delete'].includes(a[1])&&['all','booted','AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE'].includes(a[2]))fs.writeFileSync(process.env.MOBILE_FAKE_PROTECTED,'changed');
else if(a[1]==='get_app_container')console.log(process.env.MOBILE_FAKE_SANDBOX);
else if(a[1]==='bootstatus'&&process.env.MOBILE_FAKE_WAIT==='1')setInterval(()=>{},1000);
else if(a[1]==='launch'){
 if(process.env.MOBILE_FAKE_FAIL==='1')process.exit(2);
 if(process.env.MOBILE_FAKE_INPUT==='1' && (process.env.SIMCTL_CHILD_KEEL_MOBILE_INPUT!=='capture-input.json'||fs.readFileSync(path.join(docs,'capture-input.json'),'utf8')!=='replay'))process.exit(3);
 if(process.env.MOBILE_FAKE_INPUT!=='1' && process.env.SIMCTL_CHILD_KEEL_MOBILE_INPUT!==undefined)process.exit(4);
 const ticks=process.env.SIMCTL_CHILD_KEEL_MOBILE_TICKS.split(',').map(Number),width=Number(process.env.SIMCTL_CHILD_KEEL_MOBILE_WIDTH),height=Number(process.env.SIMCTL_CHILD_KEEL_MOBILE_HEIGHT);
 const png=Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYGD4DwABBAEAX+XDSwAAAABJRU5ErkJggg==','base64');
 if(process.env.MOBILE_FAKE_BAD_PNG==='1')png[30]^=1;
 for(const t of ticks)fs.writeFileSync(path.join(docs,'frame-'+t+'.png'),png);
 fs.writeFileSync(path.join(docs,'capture.json'),JSON.stringify({schema:'keel-mobile-capture@1',ok:true,target:'ios',renderer:process.env.MOBILE_FAKE_BAD_RENDERER==='1'?'fake software':'fake Metal test-only',width,height,frames:ticks.map(t=>({tick:t,file:'frame-'+t+'.png',camera:null,objects:[],visibility:'unknown',errors:[]})),errors:[]}));
}
`, { mode: 0o755 })
const env = { ...process.env, PATH: bin + ':' + process.env.PATH, MOBILE_FAKE_LOG: log, MOBILE_FAKE_SANDBOX: sandbox, MOBILE_FAKE_CREATED: created, MOBILE_FAKE_PROTECTED: protectedDevice, SIMCTL_CHILD_KEEL_MOBILE_INPUT: 'stale-input.json' }
let index = 0
async function run(mode) {
  const seq = index++, out = join(root, `out-${seq}`), scratch = join(root, `scratch-${seq}`)
  mkdirSync(out); mkdirSync(scratch); rmSync(log, { force: true })
  for (const p of readdirSync(join(sandbox, 'Documents'))) rmSync(join(sandbox, 'Documents', p))
  const request = join(root, `request-${seq}.json`), summary = join(root, `summary-${seq}.json`)
  if (mode === 'summary-collision') writeFileSync(summary, 'other owner')
  const input = join(root, `input-${seq}.json`); writeFileSync(input, 'replay')
  writeFileSync(request, JSON.stringify({ schema:'molten-capture-request@1', target:'ios', exact:false, entry:request, artifact:root, output:out, scratch, width:1, height:1, at:[0,2], ...(mode === 'input' ? { input } : {}) }))
  const child = spawn(process.execPath, [runner, request, summary], { env: { ...env, MOBILE_FAKE_CREATE: ['all', 'booted'].includes(mode) ? mode : '', MOBILE_FAKE_BAD_RENDERER: mode === 'bad-renderer' ? '1' : '0', MOBILE_FAKE_BAD_PNG: mode === 'bad-png' ? '1' : '0', MOBILE_FAKE_INPUT: mode === 'input' ? '1' : '0', MOBILE_FAKE_WAIT: ['signal', 'timeout'].includes(mode) ? '1' : '0', MOBILE_FAKE_FAIL: mode === 'fail' ? '1' : '0', KEEL_MOBILE_TIMEOUT_MS: mode === 'timeout' ? '1000' : '600000' }, stdio: 'ignore' })
  let signalled = 0
  if (mode === 'signal') {
    for (let i=0; i<200; i++) { if (existsSync(log) && readFileSync(log,'utf8').includes('bootstatus')) break; await new Promise(r=>setTimeout(r,20)) }
    assert.ok(existsSync(log) && readFileSync(log,'utf8').includes('bootstatus')); signalled = Date.now(); child.kill('SIGTERM')
  }
  const code = await new Promise(r => child.once('close', r))
  if (signalled) assert.ok(Date.now() - signalled < 6500, 'fake-device SIGTERM cleanup exceeded SDK grace')
  const text = readFileSync(summary, 'utf8'), result = mode === 'summary-collision' ? null : JSON.parse(text), calls = readFileSync(log, 'utf8')
  if (!['all', 'booted'].includes(mode)) assert.match(calls, /"shutdown","12345678-1234-1234-1234-123456789ABC"/)
  else {
    assert.doesNotMatch(calls, /"(?:shutdown|delete)","(?:all|booted|AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE)"/)
    assert.equal(readFileSync(protectedDevice, 'utf8'), 'untouched')
    assert.match(result.errors[0], /invalid owned device identifier/)
    assert.match(readFileSync(created, 'utf8'), /^keel-capture-[0-9a-f]{24}$/)
    console.log(`invalid simctl create ${mode}: owned UUID deleted; protected device unchanged`)
  }
  assert.match(calls, /"delete","12345678-1234-1234-1234-123456789ABC"/)
  assert.deepEqual(readdirSync(scratch), [])
  if (mode === 'summary-collision') { assert.notEqual(code, 0); assert.equal(text, 'other owner'); assert.deepEqual(readdirSync(out), []) }
  else if (mode === 'ok' || mode === 'input') { assert.equal(code, 0); assert.deepEqual(result.frames.map(f=>f.tick), [0,2]); assert.equal(result.renderer, 'fake Metal test-only') }
  else { assert.notEqual(code, 0); assert.equal(result.ok, false); assert.deepEqual(readdirSync(out), []) }
}
try { await run('ok'); await run('input'); await run('fail'); await run('bad-png'); await run('bad-renderer'); await run('summary-collision'); await run('all'); await run('booted'); await run('signal'); await run('timeout'); console.log('mobile runner fake-device transport and owned cleanup pass (not native proof)') }
finally { rmSync(root, { recursive:true, force:true }) }
