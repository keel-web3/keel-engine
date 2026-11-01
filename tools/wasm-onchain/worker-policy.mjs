#!/usr/bin/env node
// The viewer sandbox's policy in a real browser: a sandboxed frame with the exact CSP, a blob worker, WASM compiled inside it.
//   node tools/wasm-onchain/worker-policy.mjs <chrome|firefox|webkit>
// The grant must run, and the policy without WebAssembly must still refuse.
import {createServer} from 'node:http';import {createRequire} from 'node:module';import os from 'node:os';
const name=process.argv[2]??'chrome',pw=createRequire((process.env.PLAYWRIGHT_ROOT??os.homedir()+'/.keel/keel-trailer')+'/')('playwright');
const csp=(worker,wasm)=>`default-src 'none'; base-uri 'none'; form-action 'none'; object-src 'none'; frame-src 'none'; child-src 'none'; manifest-src 'none'; connect-src blob:; worker-src ${worker}; script-src 'unsafe-inline' data: blob:${wasm}; style-src 'unsafe-inline' data: blob:; img-src data: blob:; media-src data: blob:; font-src data: blob:`;
const inner=(policy)=>`<!doctype html><meta http-equiv="Content-Security-Policy" content="${policy}"><script>const code='onmessage=async()=>{let net="blocked";try{await fetch("https://example.com/");net="open"}catch{}const m=await WebAssembly.instantiate(new Uint8Array([0,97,115,109,1,0,0,0,1,5,1,96,0,1,127,3,2,1,0,7,5,1,1,102,0,0,10,6,1,4,0,65,42,11]));postMessage({value:m.instance.exports.f(),net})}';const say=(v)=>parent.postMessage(v,"*");try{const w=new Worker(URL.createObjectURL(new Blob([code],{type:"text/javascript"})));w.onmessage=(e)=>say({ran:true,...e.data});w.onerror=()=>say({ran:false,error:"worker error"});w.postMessage(0);setTimeout(()=>say({ran:false,error:"silent"}),6000);}catch(e){say({ran:false,error:String(e)});}<\/script>`;
const page=(policy)=>`<!doctype html><iframe id=f sandbox="allow-scripts"></iframe><script>addEventListener("message",(e)=>{document.title=JSON.stringify(e.data)});f.srcdoc=${JSON.stringify(inner(policy)).replaceAll('</','<\\/')};<\/script>`;
const pages={'/grant':page(csp('blob:'," 'wasm-unsafe-eval'")),'/none':page(csp("'none'",''))};
const server=createServer((q,r)=>{r.writeHead(200,{'content-type':'text/html'});r.end(pages[q.url]??'');}).listen(0,'127.0.0.1');await new Promise((r)=>server.once('listening',r));
const browser=name==='firefox'?await pw.firefox.launch():name==='webkit'?await pw.webkit.launch():await pw.chromium.launch({channel:'chrome'}),out={browser:name,version:browser.version()};
for(const path of ['/grant','/none']){const tab=await browser.newPage();await tab.goto(`http://127.0.0.1:${server.address().port}${path}`);await tab.waitForFunction(()=>document.title.length>0,null,{timeout:20000}).catch(()=>{});out[path.slice(1)]=await tab.title();await tab.close();}
await browser.close();server.close();console.log(JSON.stringify(out));
