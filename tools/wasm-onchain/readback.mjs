#!/usr/bin/env node
// Reads a work's tokenURI from a chain, unpacks what came back, and writes the bytes to test. Nothing is taken from local copies.
//   node tools/wasm-onchain/readback.mjs <work> <collection> [--rpc <url>]
import {mkdirSync,writeFileSync} from 'node:fs';import {createHash} from 'node:crypto';import path from 'node:path';
const ROOT=path.resolve(import.meta.dirname,'../..'),[work,collection]=process.argv.slice(2),at=process.argv.indexOf('--rpc'),rpc=at<0?'https://ethereum-sepolia-rpc.publicnode.com':process.argv[at+1];
const call=async(method,params)=>{const r=await (await fetch(rpc,{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({jsonrpc:'2.0',id:1,method,params})})).json();if(r.error)throw Error(JSON.stringify(r.error));return r.result;};
const id=Number(await call('eth_chainId',[]));if(id!==11155111)throw Error(`chain ${id}`);
const data='0xc87b56dd'+'1'.padStart(64,'0'),block=await call('eth_blockNumber',[]),gas=await call('eth_estimateGas',[{to:collection,data}]).catch((e)=>`none: ${e.message.slice(0,100)}`),ret=await call('eth_call',[{to:collection,data},block]);
const raw=Buffer.from(ret.slice(2),'hex'),len=Number(raw.readBigUInt64BE(56)),uri=raw.subarray(64,64+len).toString('utf8');
const meta=JSON.parse(await (await fetch(uri)).text()),html=await (await fetch(meta.animation_url)).text(),image=await (await fetch(meta.image)).arrayBuffer();
const dir=path.join(ROOT,'out/wasm-onchain',work,at<0?'sepolia':'fork');mkdirSync(dir,{recursive:true});writeFileSync(path.join(dir,'tokenURI.raw'),uri);writeFileSync(path.join(dir,'token.html'),html);
const locators=(html.match(/(?:https?|ipfs|ar|web3):\/\/[^\s"'`)\\]+/g)??[]).filter((u)=>!u.includes('www.w3.org'));
console.log(JSON.stringify({work,collection,block:Number(block),rpc:new URL(rpc).host,tokenUriBytes:len,tokenUriSha256:'0x'+createHash('sha256').update(uri).digest('hex'),readGas:typeof gas==='string'&&gas.startsWith('0x')?Number(gas):gas,scheme:uri.slice(0,36),name:meta.name,imageBytes:image.byteLength,htmlBytes:html.length,keelSchema:meta.keel_schema,locators:[...new Set(locators)].slice(0,8)},null,1));
