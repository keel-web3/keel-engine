#!/usr/bin/env node
// Publishes one work to Sepolia through the SDK's creator compiler, one transaction at a time.
//   node tools/wasm-onchain/publish.mjs <work> --dry                       compile only, reads the chain, sends nothing. Works: dual, wasm-only, textures, textures-int
//   node tools/wasm-onchain/publish.mjs <work> --fork <url>                send to a local fork, by impersonation
//   KEEL_DEPLOYER_PK=... node tools/wasm-onchain/publish.mjs <work>        send to Sepolia
// Every send: chain id checked, gas estimated live, receipt status checked, line logged. Any failure stops the run; a failed call is never resent.
import {appendFileSync,existsSync,mkdirSync,readFileSync,writeFileSync} from 'node:fs';import {createHash} from 'node:crypto';import {createRequire} from 'node:module';import path from 'node:path';import {pathToFileURL} from 'node:url';
const ROOT=path.resolve(import.meta.dirname,'../..'),SDK=process.env.KEEL_SDK_DIST??path.resolve(ROOT,'../../keel-sdk/packages/sdk/dist');
const {compileKeelCreatorPreparedPublication,createKeelRpcPool}=await import(pathToFileURL(path.join(SDK,'index.js')).href);
const {KEEL_BUNDLED_NETWORK_INDEX}=await import(pathToFileURL(path.join(SDK,'network-index.js')).href);
const need=createRequire(path.join(SDK,'../package.json')),{createPublicClient,createWalletClient,http}=await import(pathToFileURL(need.resolve('viem')).href),{privateKeyToAccount}=await import(pathToFileURL(need.resolve('viem/accounts')).href),{sepolia}=await import(pathToFileURL(need.resolve('viem/chains')).href);
const CHAIN_ID=11155111,OWNER='0x5E2a993c132A6869b9e636D139E1Ba698F7918F0',SEND_RPC=process.env.SEND_RPC??'https://ethereum-sepolia-rpc.publicnode.com',MAX_TX_GAS=60_000_000n;
const work=process.argv[2],dry=process.argv.includes('--dry'),forkAt=process.argv.indexOf('--fork'),fork=forkAt<0?null:process.argv[forkAt+1];
const WORKS={dual:['KEEL Parts, dual','KPD','keel/materials as a dual module: its JavaScript, with kernels from one shared WASM object. A testnet proof.','sprint-5'],'wasm-only':['KEEL Parts, WASM only','KPW','The same WASM object with no module JavaScript. A testnet proof.','sprint-5'],textures:['KEEL Parts, textures','KPT','keel/materials textures painted inside WASM, with no module JavaScript. Pixels equal the dual token. A testnet proof.','wasm-textures'],'textures-int':['KEEL Parts, integer textures','KPI','keel/materials textures painted in integer maths inside WASM, with no module JavaScript. A testnet proof.','wasm-textures']};
if(!WORKS[work])throw Error(`The work is one of ${Object.keys(WORKS).join(', ')}`);
const DIR=path.join(ROOT,'out/wasm-onchain',work),CHAIN=path.join(DIR,fork?'fork':'sepolia');mkdirSync(CHAIN,{recursive:true});
const LOG=fork?path.join(CHAIN,'transactions.jsonl'):path.join(ROOT,'docs/evidence',WORKS[work][3],'transactions.jsonl');mkdirSync(path.dirname(LOG),{recursive:true});
const resources=JSON.parse(readFileSync(path.join(DIR,'resources.json'),'utf8')).map((r)=>({id:r.id,aliases:r.aliases,role:r.role,mediaType:r.mediaType,bytes:new Uint8Array(readFileSync(path.join(DIR,r.file)))}));
const poster=new Uint8Array(readFileSync(path.join(DIR,'poster.png')));
const [title,symbol,description]=WORKS[work];
const sourceRevision=`0x${createHash('sha256').update(Buffer.concat([...resources.map((r)=>r.bytes),poster])).digest('hex')}`;
// A fork compiles from the live chain too, so it must start from the block the plan saw.
const pool=createKeelRpcPool({rpcUrls:['https://sepolia.gateway.tenderly.co','https://ethereum-sepolia-public.nodies.app','https://1rpc.io/sepolia',SEND_RPC],chainId:CHAIN_ID,minIntervalMs:250,timeoutMs:30000});
const compile=async()=>{const gasPrice=BigInt(await pool.request({method:'eth_gasPrice',params:[]}));
  const compiled=await compileKeelCreatorPreparedPublication({pool,index:KEEL_BUNDLED_NETWORK_INDEX,selection:{chainId:CHAIN_ID},publication:{resources,poster:{bytes:poster,mediaType:'image/png'},description},
    identity:{id:`keel-part-${work}`,actorId:'keel-engine-sprint-5',owner:OWNER,sourceRevision,settingsRevision:'inline-compact-default'},
    collection:{name:title,symbol,royaltyReceiver:OWNER,royaltyBps:0n,metadataDigest:`0x${createHash('sha256').update(description).digest('hex')}`},recipient:OWNER,
    gas:{maximumTransactionGas:MAX_TX_GAS,maximumReadGas:60_000_000n,collectionOverheadGas:100_000n,maximumTokenUriBytes:2_000_000,gasPrice:`0x${(gasPrice*3n+1n).toString(16)}`}});
  const calls=compiled.journal.steps.map((s)=>({phase:s.phase,to:s.call.to,data:s.call.data,value:(s.call.value??0n).toString()}));
  return {sourceRevision,collection:compiled.journal.collection??null,calls,summary:{sourceBytes:compiled.sourceBytes,newStoredBytes:compiled.newStoredBytes,reusedStoredBytes:compiled.reusedStoredBytes,platformFee:compiled.platformFee,completeTokenURIBytes:compiled.completeTokenURIBytes,expectedTokenURISha256:compiled.expectedTokenURISha256,journalKeys:Object.keys(compiled.journal).join(',')}};};
const PLAN=path.join(CHAIN,'calls.json'),cached=existsSync(PLAN)?JSON.parse(readFileSync(PLAN,'utf8')):null,plan=cached?.sourceRevision===sourceRevision&&!dry?cached:await compile();if(!dry)writeFileSync(PLAN,JSON.stringify(plan));
const count={};for(const c of plan.calls)count[c.phase]=(count[c.phase]??0)+1;console.log(JSON.stringify({work,...plan.summary,calls:plan.calls.length,count,dataBytes:plan.calls.reduce((n,c)=>n+(c.data.length-2)/2,0)}));
if(dry)process.exit(0);
const rpc=fork??SEND_RPC,client=createPublicClient({chain:sepolia,transport:http(rpc,{timeout:120000})});
const account=fork?OWNER:privateKeyToAccount(process.env.KEEL_DEPLOYER_PK??(()=>{throw Error('KEEL_DEPLOYER_PK is not set');})());
if((fork?OWNER:account.address)!==OWNER)throw Error('The key is not the owner');
const wallet=createWalletClient({account,chain:sepolia,transport:http(rpc,{timeout:120000})});
if(fork)await client.request({method:'anvil_impersonateAccount',params:[OWNER]});
const STATE=path.join(CHAIN,'state.json'),state=existsSync(STATE)&&JSON.parse(readFileSync(STATE,'utf8')).sourceRevision===sourceRevision?JSON.parse(readFileSync(STATE,'utf8')):{sourceRevision,nextIndex:0};
const save=()=>writeFileSync(STATE,JSON.stringify(state,null,1));
const stopped=()=>{const halt=path.join(CHAIN,'FAILED');if(existsSync(halt))throw Error(`Stopped: ${readFileSync(halt,'utf8')}. Read it before anything else is sent.`);};
// A hash is saved before its receipt is awaited. A timeout here says nothing about the chain, so a resume asks for that receipt and never sends the call again.
const settle=async(i,call,hash,estimate,gas)=>{
  const receipt=await client.waitForTransactionReceipt({hash,timeout:600000}),line={work,index:i,purpose:call.phase,to:call.to,hash,estimate:String(estimate),gasLimit:String(gas),gasUsed:receipt.gasUsed.toString(),effectiveGasPrice:receipt.effectiveGasPrice?.toString(),feeWei:(receipt.gasUsed*(receipt.effectiveGasPrice??0n)).toString(),status:receipt.status,block:receipt.blockNumber.toString()};
  appendFileSync(LOG,JSON.stringify(line)+'\n');
  if(receipt.status!=='success'){writeFileSync(path.join(CHAIN,'FAILED'),`call ${i} ${call.phase} ${hash}`);throw Error(`Call ${i} (${call.phase}) reverted: ${hash}`);}
  delete state.pending;state.nextIndex=i+1;state.block=receipt.blockNumber.toString();save();console.log(`${i+1}/${plan.calls.length} ${call.phase} ${receipt.gasUsed} ${hash}`);
};
if(state.pending){const {index,hash,estimate,gas}=state.pending;console.log(`checking the receipt of call ${index}: ${hash}`);await settle(index,plan.calls[index],hash,estimate,gas);}
for(;state.nextIndex<plan.calls.length;){
  stopped();
  const i=state.nextIndex,call=plan.calls[i],id=await client.getChainId();
  // Public RPCs are load balanced, and a node behind the last receipt estimates against old state: an object made a block ago reads as missing.
  if(state.block)for(const started=Date.now();await client.getBlockNumber({cacheTime:0})<BigInt(state.block);await new Promise((r)=>setTimeout(r,2000)))if(Date.now()-started>120000)throw Error(`The RPC is still behind block ${state.block}. Nothing sent.`);
  if(id!==CHAIN_ID)throw Error(`Chain id is ${id}, not ${CHAIN_ID}. Nothing sent.`);
  // An estimate sends nothing, so asking again is safe and may reach a node that has caught up. A revert that lasts stops the run with nothing sent.
  let estimate;for(let attempt=1;estimate===undefined;attempt+=1){try{estimate=await client.estimateGas({account:OWNER,to:call.to,data:call.data,value:BigInt(call.value)});}catch(e){if(attempt>=5)throw e;console.log(`call ${i}: estimate ${attempt} refused, nothing sent`);await new Promise((r)=>setTimeout(r,12000));}}
  const gas=estimate*115n/100n;
  if(gas>MAX_TX_GAS)throw Error(`Call ${i} (${call.phase}) wants ${gas} gas, over the ${MAX_TX_GAS} ceiling. Nothing sent.`);
  const block=await client.getBlock(),tip=await client.estimateMaxPriorityFeePerGas().catch(()=>1n),maxFeePerGas=block.baseFeePerGas*2n+tip;
  const hash=await wallet.sendTransaction({to:call.to,data:call.data,value:BigInt(call.value),gas,maxPriorityFeePerGas:tip,maxFeePerGas});
  state.pending={index:i,hash,estimate:estimate.toString(),gas:gas.toString()};save();
  await settle(i,call,hash,estimate,gas);
}
console.log('published',STATE);
