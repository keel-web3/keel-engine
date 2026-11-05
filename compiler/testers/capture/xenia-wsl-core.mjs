// Validate the explicitly configured Windows core without executing PE on Linux.
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { closeSync, existsSync, openSync, readFileSync, readSync, statSync } from 'node:fs'
import { release } from 'node:os'
import { isAbsolute, resolve } from 'node:path'

const pin='93694643967809a787c450a8683ff51e4085f033'
const names=['KEEL_CAPTURE_XENIA_WINDOWS_CORE','KEEL_CAPTURE_XENIA_WINDOWS_NODE','KEEL_CAPTURE_XENIA_WINDOWS_PYTHON','KEEL_CAPTURE_XENIA_WINDOWS_STAGE']
export const bridgeRequested = () => names.some(name => !!process.env[name])
export function bridgeCore() {
  if (process.platform !== 'linux' || !/microsoft/i.test(release())) throw Error('Xenia Windows bridge requires WSL')
  for (const name of names.slice(0,3)) if (!/^[A-Za-z]:[\\/]/.test(process.env[name] || '')) throw Error(`${name} must be an absolute Windows path`)
  const stage=process.env[names[3]]
  if (!stage || !isAbsolute(stage) || !resolve(stage).startsWith('/mnt/c/') || !existsSync(stage) || !statSync(stage).isDirectory()) throw Error(`${names[3]} must be an existing absolute /mnt/c/ directory`)
  const converted=spawnSync('wslpath',['-u',process.env[names[0]]],{encoding:'utf8',timeout:5000})
  if (converted.error || converted.status !== 0 || !isAbsolute((converted.stdout || '').trim())) throw Error('cannot resolve KEEL_CAPTURE_XENIA_WINDOWS_CORE')
  const path=converted.stdout.trim()
  if (statSync(path+'.json').size > 65536) throw Error('Xenia core receipt exceeds limit')
  const receipt=readFileSync(path+'.json')
  const info=JSON.parse(receipt)
  if (info.schema !== 'keel-xenia-capture@1' || info.source !== pin || !/^[0-9a-f]{64}$/.test(info.sha256 || '')) throw Error('invalid pinned Xenia core receipt')
  const stat=statSync(path)
  if (!stat.isFile() || stat.size < 1 || stat.size > 268435456) throw Error('invalid Xenia core size')
  const digest=createHash('sha256'),fd=openSync(path,'r'),buffer=Buffer.alloc(65536)
  try { for(let n;(n=readSync(fd,buffer,0,buffer.length,null))>0;) digest.update(buffer.subarray(0,n)) } finally { closeSync(fd) }
  if (digest.digest('hex') !== info.sha256) throw Error('Xenia core does not match its receipt')
  return {path,receipt,sha256:info.sha256,source:info.source}
}
