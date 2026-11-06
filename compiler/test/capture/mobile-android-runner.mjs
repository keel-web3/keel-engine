// Fake Android tools verify ownership and transport only; this is not emulator proof.
import { strict as assert } from 'node:assert'
import { spawn } from 'node:child_process'
import { existsSync, mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { basename, join, resolve } from 'node:path'

const runner = resolve(process.argv[2]), root = mkdtempSync(join(tmpdir(), 'android owned test '))
const sdk = join(root, 'sdk'), events = join(root, 'events'), device = join(root, 'device'), name = join(root, 'avd-name')
for (const d of ['platform-tools', 'emulator', 'cmdline-tools/latest/bin', 'system-images/android-36/google_apis/arm64-v8a']) mkdirSync(join(sdk, d), { recursive: true })
mkdirSync(device); writeFileSync(join(sdk, 'system-images/android-36/google_apis/arm64-v8a/source.properties'), 'test')
const fake = `#!/usr/bin/env node
const fs=require('node:fs'),path=require('node:path'),role=path.basename(process.argv[1]),a=process.argv.slice(2);
fs.appendFileSync(process.env.MOBILE_FAKE_EVENTS,JSON.stringify({role,a,pid:process.pid,home:process.env.HOME,user:process.env.ANDROID_USER_HOME,avd:process.env.ANDROID_AVD_HOME,emu:process.env.ANDROID_EMULATOR_HOME,tmp:process.env.TMPDIR,socket:process.env.ADB_SERVER_SOCKET,keys:process.env.ADB_VENDOR_KEYS,sdkHome:process.env.ANDROID_SDK_HOME,prefs:process.env.ANDROID_PREFS_ROOT})+'\\n');
if(role==='avdmanager')fs.writeFileSync(process.env.MOBILE_FAKE_NAME,a[a.indexOf('-n')+1]);
else if(a.includes('nodaemon'))setTimeout(()=>require('node:net').createServer(s=>s.destroy()).listen(Number(a[a.indexOf('-P')+1]),'127.0.0.1'),200);
else if(role==='emulator')setInterval(()=>{},1000);
else if(a.includes('wait-for-device')&&process.env.MOBILE_FAKE_WAIT==='1'){fs.writeFileSync(process.env.MOBILE_FAKE_READY,'ready');setInterval(()=>{},1000)}
else if(a.includes('getprop'))console.log('1');
else if(a.includes('emu')&&a.includes('avd'))console.log((process.env.MOBILE_FAKE_WRONG_AVD==='1'?'someone-else':fs.readFileSync(process.env.MOBILE_FAKE_NAME,'utf8'))+'\\nOK');
else if(a.includes('exec-out')&&process.env.MOBILE_FAKE_LEAK==='1'){
 const code="process.on('SIGTERM',()=>{});require('node:fs').appendFileSync(process.env.MOBILE_FAKE_PIDS,process.pid+'\\\\n');setInterval(()=>{},1000)";
 const before=fs.existsSync(process.env.MOBILE_FAKE_PIDS)?fs.readFileSync(process.env.MOBILE_FAKE_PIDS,'utf8').length:0;
 require('node:child_process').spawn(process.execPath,['-e',code],{stdio:['ignore','inherit','ignore']});
 const timer=setInterval(()=>{if(fs.existsSync(process.env.MOBILE_FAKE_PIDS)&&fs.readFileSync(process.env.MOBILE_FAKE_PIDS,'utf8').length>before){clearInterval(timer);process.exit(0)}},10);
}
else if(a.includes('exec-out')){const file=path.basename(a[a.indexOf('cat')+1]),bytes=fs.readFileSync(path.join(process.env.MOBILE_FAKE_DEVICE,file)),mark=path.join(process.env.MOBILE_FAKE_DEVICE,'truncated-'+file);if(process.env.MOBILE_FAKE_TRUNCATE==='1'&&['frame-0.png','capture.json'].includes(file)&&!fs.existsSync(mark)){fs.writeFileSync(mark,'1');process.stdout.write(bytes.subarray(0,24))}else process.stdout.write(bytes)}
else if(a.includes('run-as')&&a.includes('sh')&&a.includes('-c'))process.stdin.pipe(fs.createWriteStream(path.join(process.env.MOBILE_FAKE_DEVICE,'capture-input.json')));
else if(a.includes('am')&&a.includes('start')){
 const args=a[a.indexOf('args')+1],ticks=/--keel-ticks ([0-9,]+)/.exec(args)[1].split(',').map(Number);
 if(process.env.MOBILE_FAKE_INPUT==='1'&&(!args.includes('--replay-file capture-input.json')||fs.readFileSync(path.join(process.env.MOBILE_FAKE_DEVICE,'capture-input.json'),'utf8')!=='replay'))process.exit(3);
 const png=Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYGD4DwABBAEAX+XDSwAAAABJRU5ErkJggg==','base64');
 for(const t of ticks)fs.writeFileSync(path.join(process.env.MOBILE_FAKE_DEVICE,'frame-'+t+'.png'),png);
 fs.writeFileSync(path.join(process.env.MOBILE_FAKE_DEVICE,'capture.json'),JSON.stringify({schema:'keel-mobile-capture@1',ok:true,target:'android',renderer:'fake Vulkan test-only',width:1,height:1,frames:ticks.map(t=>({tick:t,file:'frame-'+t+'.png',camera:null,objects:[],visibility:'unknown',errors:[]})),errors:[]}));
}
`
for (const p of ['platform-tools/adb', 'emulator/emulator', 'cmdline-tools/latest/bin/avdmanager']) writeFileSync(join(sdk,p), fake, { mode:0o755 })
let sequence = 0
async function run(mode) {
  const signal = mode === 'signal'
  const n = sequence++, out = join(root,`out-${n}`), scratch = join(root,`scratch-${n}`), ready = join(root,`ready-${n}`), pids = join(root,`pids-${n}`)
  mkdirSync(out); mkdirSync(scratch); rmSync(events,{force:true}); rmSync(name,{force:true})
  for (const p of readdirSync(device)) rmSync(join(device,p))
  const q = join(root,`request-${n}.json`), s = join(root,`summary-${n}.json`)
  const input=join(root,`input-${n}.json`);writeFileSync(input,'replay')
  writeFileSync(q,JSON.stringify({schema:'molten-capture-request@1',target:'android',exact:false,entry:q,artifact:q,output:out,scratch,width:1,height:1,at:[0,2],...(mode==='input'?{input}:{})}))
  const env = { ...process.env, ANDROID_HOME:sdk, ANDROID_SDK_HOME:'/owner/sdk-home', ANDROID_PREFS_ROOT:'/owner/prefs', ADB_SERVER_SOCKET:'do-not-use', ADB_VENDOR_KEYS:'/owner/keys', MOBILE_FAKE_WRONG_AVD:mode==='mismatch'?'1':'0', MOBILE_FAKE_TRUNCATE:mode==='retry'?'1':'0', MOBILE_FAKE_LEAK:mode==='leak'?'1':'0', MOBILE_FAKE_PIDS:pids, MOBILE_FAKE_INPUT:mode==='input'?'1':'0', MOBILE_FAKE_EVENTS:events, MOBILE_FAKE_DEVICE:device, MOBILE_FAKE_NAME:name, MOBILE_FAKE_READY:ready, MOBILE_FAKE_WAIT:signal?'1':'0', ...(mode==='leak'?{KEEL_MOBILE_TIMEOUT_MS:'5000'}:{}) }
  delete env.KEEL_MOBILE_ANDROID_IMAGE; delete env.KEEL_MOBILE_ANDROID_PORT
  const started=Date.now(), child=spawn(process.execPath,[runner,q,s],{env,stdio:'ignore'})
  let signalled = 0
  if(signal) {
    for(let i=0;i<300&&!existsSync(ready);i++)await new Promise(r=>setTimeout(r,20))
    assert.ok(existsSync(ready)); signalled=Date.now(); child.kill('SIGTERM')
  }
  const code=await new Promise(r=>child.once('close',r)), result=JSON.parse(readFileSync(s,'utf8'))
  if(signalled)assert.ok(Date.now()-signalled<6500,'fake-device SIGTERM cleanup exceeded SDK grace')
  const success=!signal&&!['mismatch','leak'].includes(mode)
  assert.equal(code===0,success); assert.equal(result.ok,success); assert.deepEqual(readdirSync(scratch),[])
  const calls=readFileSync(events,'utf8').trim().split('\n').map(x=>JSON.parse(x))
  const create=calls.find(x=>x.role==='avdmanager'), server=calls.find(x=>x.role==='adb'&&x.a.includes('nodaemon')), emulator=calls.find(x=>x.role==='emulator')
  assert.ok(create && server && emulator); assert.ok(create.a.includes('system-images;android-36;google_apis;arm64-v8a'))
  for(const call of [create,server,emulator]) {
    assert.equal(call.home,process.env.HOME); assert.equal(call.socket,undefined); assert.equal(call.keys,undefined); assert.equal(call.sdkHome,undefined); assert.equal(call.prefs,undefined)
    for(const key of ['user','avd','emu','tmp'])assert.ok(call[key].startsWith(scratch+'/keel-mobile-'),key)
  }
  for(const pid of [server.pid,emulator.pid])assert.throws(()=>process.kill(pid,0),{code:'ESRCH'})
  if(success)assert.deepEqual(result.frames.map(f=>f.tick),[0,2])
  else assert.deepEqual(readdirSync(out),[])
  if(mode==='mismatch')assert.ok(!calls.some(x=>x.role==='adb'&&x.a.includes('install')),'another AVD must not be modified')
  if(mode==='leak') {
    assert.ok(Date.now()-started<6500,'stream descendant cleanup exceeded bound')
    assert.match(result.errors[0],/owned stream left descendants/)
    const descendants=readFileSync(pids,'utf8').trim().split('\n').map(Number)
    assert.ok(descendants.length>0)
    for(const pid of descendants)assert.throws(()=>process.kill(pid,0),{code:'ESRCH'})
    console.log(`exited stream leader: ${descendants.length} resistant descendants gone in ${Date.now()-started}ms`)
  }
  if(mode==='retry') {
    for(const file of ['frame-0.png','capture.json'])assert.equal(calls.filter(x=>x.role==='adb'&&x.a.includes('exec-out')&&x.a.includes(`files/${file}`)).length,2)
    assert.equal(calls.filter(x=>x.role==='adb'&&x.a.includes('wait-for-device')).length,3)
  }
}
try { await run('ok'); await run('input'); await run('retry'); await run('mismatch'); await run('leak'); await run('signal'); console.log('Android fake-device isolation, transport and signal cleanup pass (not native proof)') }
finally { rmSync(root,{recursive:true,force:true}) }
