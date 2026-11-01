#!/usr/bin/env node
// Opens chain-returned bytes in a real browser, under the real shell, and watches the part play. Network other than the page itself counts as a failure.
//   node tools/wasm-onchain/play.mjs <token.html|url> <chrome|firefox|webkit> [shot.png] [seconds]
import {createServer} from 'node:http';import {readFileSync} from 'node:fs';import {createRequire} from 'node:module';import os from 'node:os';
const [target,browserName='chrome',shot,seconds='6']=process.argv.slice(2);
const pw=createRequire((process.env.PLAYWRIGHT_ROOT??os.homedir()+'/.keel/keel-trailer')+'/')('playwright'),isUrl=/^https?:/.test(target);
const server=isUrl?null:createServer((_,res)=>{res.writeHead(200,{'content-type':'text/html; charset=utf-8'});res.end(readFileSync(target));}).listen(0,'127.0.0.1');if(server)await new Promise((r)=>server.once('listening',r));
const url=isUrl?target:`http://127.0.0.1:${server.address().port}/`,host=new URL(url).host;
const browser=browserName==='firefox'?await pw.firefox.launch(process.env.FIREFOX_PATH?{executablePath:process.env.FIREFOX_PATH}:{}):browserName==='webkit'?await pw.webkit.launch():await pw.chromium.launch({channel:'chrome'});
const page=await browser.newPage({viewport:{width:640,height:640}}),errors=[],network=[];
page.on('pageerror',(e)=>errors.push('page '+e.message.slice(0,300)));page.on('console',(m)=>{if(m.type()==='error')errors.push('console '+m.text().slice(0,300));});page.on('request',(r)=>{if(/^https?:/.test(r.url())&&!r.url().includes(host))network.push(r.url());});
const started=Date.now();let frame=null,result=null;
try{
  await page.goto(url,{waitUntil:'commit',timeout:60000});
  const read=async()=>{for(const f of page.frames()){try{const v=await f.evaluate(()=>globalThis.__part?JSON.parse(JSON.stringify(globalThis.__part)):null);if(v)return [f,v];}catch{}}return [null,null];};
  while(Date.now()-started<120000){[frame,result]=await read();if(result&&result.state!=='starting')break;await new Promise((r)=>setTimeout(r,300));}
  const mounted=Date.now()-started;
  if(!frame)throw Error('the part never started: '+(await page.innerText('body').catch(()=>'')).slice(0,300));
  const a=result.frames;await new Promise((r)=>setTimeout(r,Number(seconds)*1000));[frame,result]=await read();
  const canvas=await frame.evaluate(()=>{const c=document.getElementById('view'),d=c.getContext('2d').getImageData(0,0,c.width,c.height).data,seen=new Set();for(let i=0;i<d.length;i+=4)seen.add(d[i]<<16|d[i+1]<<8|d[i+2]);return {colours:seen.size};});
  if(shot)await page.screenshot({path:shot});
  result={...result,mountedMs:mounted,framesDuring:result.frames-a,canvas};
}catch(e){result={...(result??{}),state:'failed',error:e.message.slice(0,400)};}
const ok=result.state==='playing'&&result.framesDuring>0&&result.canvas?.colours>1&&(result.bits?Object.values(result.bits).every(Boolean):true)&&Object.values(result.vector??{}).every((v)=>v===true)&&result.worker?.ok===true&&network.length===0;
console.log(JSON.stringify({browser:browserName,version:browser.version(),ok,result,errors:[...new Set(errors)].slice(0,8),network:network.slice(0,5)}));
await browser.close();server?.close();process.exit(ok?0:1);
