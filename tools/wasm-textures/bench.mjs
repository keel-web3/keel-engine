#!/usr/bin/env node
// Runs the bench page in a real browser with nothing between them: the page posts its results here.
//   node tools/wasm-textures/bench.mjs <browser binary, or - for Playwright's own> <chrome|firefox|playwright-firefox|playwright-webkit> <result.json> [--serve-only]
// Starts one browser with a throwaway profile and stops that PID only.
import {spawn} from 'node:child_process';import {createRequire} from 'node:module';import {createServer} from 'node:http';import {mkdtempSync,readFileSync,rmSync,writeFileSync} from 'node:fs';import os from 'node:os';import path from 'node:path';
const [binary,kind,outFile]=process.argv.slice(2),serveOnly=process.argv.includes('--serve-only'),ROOT=path.resolve(import.meta.dirname,'../..'),PARTS=path.join(ROOT,'out/wasm-textures/parts'),port=Number(process.env.PORT??0);
const result={cold:[]};let child=null;const profile=mkdtempSync(path.join(os.tmpdir(),'wt-bench-'));
const finish=(code)=>{writeFileSync(outFile,JSON.stringify(result,null,1)+'\n');if(child)child.kill();setTimeout(()=>{try{rmSync(profile,{recursive:true,force:true});}catch{}process.exit(code);},1500);};
const server=createServer((req,res)=>{const url=new URL(req.url,'http://x');if(process.env.BENCH_TRACE)console.log(req.method,req.url);
  if(req.method==='POST'){let body='';req.on('data',(d)=>{body+=d;});req.on('end',()=>{res.end('ok');const k=url.searchParams.get('kind'),v=JSON.parse(body);if(k==='main'){Object.assign(result,v);console.log('main done');}else if(k==='cold')result.cold.push(v);else if(k==='done')finish(0);else{result.failed=v;console.log(v);finish(1);}});return;}
  try{if(url.pathname==='/'){res.writeHead(200,{'content-type':'text/html; charset=utf-8'});res.end(readFileSync(path.join(import.meta.dirname,'bench-page.html')));return;}
    const file=path.join(PARTS,path.basename(url.pathname));res.writeHead(200,{'content-type':file.endsWith('.wasm')?'application/wasm':'text/javascript'});res.end(readFileSync(file));}catch{res.writeHead(404);res.end();}
});
server.listen(port,'127.0.0.1',()=>{const url=`http://127.0.0.1:${server.address().port}/`;console.log(url);if(serveOnly)return;
  // Stock Firefox on this Mac starts headless and never opens the page, so Mac runs go through Playwright's builds.
  if(kind.startsWith('playwright-')){const pw=createRequire(os.homedir()+'/.keel/keel-trailer/')('playwright'),type=pw[kind.slice(11)];type.launch(binary==='-'?{}:{executablePath:binary}).then(async(b)=>{const page=await b.newPage();await page.goto(url);process.on('exit',()=>b.close());});return;}
  if(kind==='firefox')writeFileSync(path.join(profile,'user.js'),['browser.aboutwelcome.enabled",false','datareporting.policy.dataSubmissionEnabled",false','browser.shell.checkDefaultBrowser",false','browser.startup.page",1',`browser.startup.homepage","${url}"`].map((p)=>`user_pref("${p});`).join('\n'));
  const args=kind==='firefox'?['--headless','--no-remote','--profile',profile,url]:['--headless=new','--no-first-run','--no-default-browser-check',`--user-data-dir=${profile}`,url];
  child=spawn(binary,args,{stdio:'ignore'});console.log('browser pid',child.pid);});
setTimeout(()=>{result.failed='timed out';finish(1);},Number(process.env.BENCH_TIMEOUT_MS??540000));
