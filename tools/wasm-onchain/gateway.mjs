#!/usr/bin/env node
// Reads a work through public web3:// gateways and holds what comes back to the bytes eth_call returned.
//   node tools/wasm-onchain/gateway.mjs <work> <collection>     needs readback.mjs's sepolia/tokenURI.raw
import {createHash} from 'node:crypto';import {mkdirSync,readFileSync,writeFileSync} from 'node:fs';import path from 'node:path';
const ROOT=path.resolve(import.meta.dirname,'../..'),[work,collection]=process.argv.slice(2),dir=path.join(ROOT,'out/wasm-onchain',work,'sepolia'),direct=readFileSync(path.join(dir,'tokenURI.raw'),'utf8'),sha=(b)=>'0x'+createHash('sha256').update(b).digest('hex');
const routes=[['web3gateway.dev',`https://${collection}.sep.web3gateway.dev/tokenURI/1?returns=(string)`],['w3link.io',`https://${collection}.sep.w3link.io/tokenURI/1?returns=(string)`],['w3link.io chain id',`https://${collection}.11155111.w3link.io/tokenURI/1?returns=(string)`]],out=[];
for(const [name,url] of routes){try{const started=Date.now(),res=await fetch(url,{signal:AbortSignal.timeout(60000)}),text=await res.text(),[uri]=JSON.parse(text),same=uri===direct;
  if(same){const meta=JSON.parse(await (await fetch(uri)).text()),html=await (await fetch(meta.animation_url)).text();mkdirSync(path.join(dir,'gateway'),{recursive:true});writeFileSync(path.join(dir,'gateway',`${name.replaceAll(' ','-')}.html`),html);}
  out.push({name,status:res.status,bytes:Buffer.byteLength(uri),ms:Date.now()-started,sha256:sha(uri),sameAsEthCall:same});}catch(e){out.push({name,error:String(e.message).slice(0,120)});}}
console.log(JSON.stringify({work,collection,direct:sha(direct),routes:out},null,1));process.exit(out.some((r)=>r.sameAsEthCall)?0:1);
