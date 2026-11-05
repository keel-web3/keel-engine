#!/usr/bin/env node
// Contract stub for CLI plumbing only; it does not render a game.
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { deflateSync } from 'node:zlib';
import { dirname, join } from 'node:path';
const req = JSON.parse(readFileSync(process.argv[2]));
const start = join(dirname(process.argv[2]), 'source', 'start.json');
if (existsSync(start)) req.testGeneratedStart = JSON.parse(readFileSync(start, 'utf8'));
function crc(b) { let c=0xffffffff; for(const x of b) { c^=x; for(let i=0;i<8;i++) c=(c>>>1)^((c&1)?0xedb88320:0); } return (c^0xffffffff)>>>0; }
function chunk(type,data) { const t=Buffer.from(type), n=Buffer.alloc(4), c=Buffer.alloc(4); n.writeUInt32BE(data.length); c.writeUInt32BE(crc(Buffer.concat([t,data]))); return Buffer.concat([n,t,data,c]); }
const ihdr=Buffer.alloc(13); ihdr.writeUInt32BE(req.width); ihdr.writeUInt32BE(req.height,4); ihdr[8]=8; ihdr[9]=6;
const frames=req.at.map(tick=>{ const raw=Buffer.alloc((req.width*4+1)*req.height); for(let y=0;y<req.height;y++) for(let x=0;x<req.width;x++) { let p=y*(req.width*4+1)+1+x*4; raw[p]=tick%256; raw[p+3]=255; } const png=Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',ihdr),chunk('IDAT',deflateSync(raw)),chunk('IEND',Buffer.alloc(0))]); const path=join(req.output,`frame ${tick}.png`); writeFileSync(path,png); return {tick,path,camera:null,objects:[],errors:[]}; });
writeFileSync(join(req.output,'stub-request.json'),JSON.stringify(req));
writeFileSync(join(req.output,'stub-scratch.txt'),dirname(process.argv[2]));
writeFileSync(process.argv[3],JSON.stringify({schema:'molten-capture@1',ok:true,entry:req.entry,target:req.target,exact:req.exact,width:req.width,height:req.height,frames,errors:[]}));
