// Build and probe one opt-in tester against already installed pinned core sources.
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { chmodSync, constants, copyFileSync, existsSync, linkSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, statfsSync, unlinkSync, writeFileSync } from 'node:fs'
import { homedir } from 'node:os'
import { basename, dirname, isAbsolute, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { bridgeCore, bridgeRequested } from './xenia-wsl-core.mjs'
const [family, output] = process.argv.slice(2)
const here = dirname(fileURLToPath(import.meta.url)), home = homedir()
const result = { schema: 'keel-capture-setup@1', ok: false, family, errors: [] }
let temp, stage, buildStage
const choose = (...paths) => process.env.KEEL_CAPTURE_ONLY_ENV === '1' ? (paths[0] && existsSync(paths[0]) ? paths[0] : undefined) : paths.find(p => p && existsSync(p))
try {
  if (!['sameboy', 'mgba', 'ares16', 'ares-n64', 'melonds', 'ppsspp', 'dolphin', 'azahar', 'flycast', 'cemu', 'rpcs3', 'pcsx2', 'xemu', 'xenia'].includes(family) || !output || !isAbsolute(output) || process.argv.length !== 4) throw Error('usage: node setup.mjs FAMILY /absolute/output')
  if (family === 'xenia' && process.platform === 'linux' && bridgeRequested()) {
    const core=bridgeCore()
    if (existsSync(output) || existsSync(output+'.json')) throw Error('output exists; choose a new capture tester path')
    mkdirSync(dirname(output),{recursive:true});buildStage=mkdtempSync(join(dirname(output),'.keel-xenia-alias-'))
    const alias=join(buildStage,'core'),receipt=join(buildStage,'receipt.json')
    copyFileSync(core.path,alias,constants.COPYFILE_EXCL)
    if (createHash('sha256').update(readFileSync(alias)).digest('hex') !== core.sha256) throw Error('Xenia core changed while creating the alias')
    chmodSync(alias,0o755);writeFileSync(receipt,core.receipt,{flag:'wx'})
    const created=[]
    try { linkSync(receipt,output+'.json');created.push(output+'.json');linkSync(alias,output);created.push(output) }
    catch (e) { for (const path of created.reverse()) unlinkSync(path);throw e }
    result.ok=true;result.tester=resolve(output);result.version='keel-xenia-capture@1';result.coreSource=core.source;result.testerSha256='sha256:'+core.sha256;result.route='xenia-wsl-alias'
  } else if (['pcsx2','xemu','xenia'].includes(family)) {
    if (family === 'xenia' && process.platform !== 'win32') throw Error('Xenia D3D12 capture requires Windows')
    const variable = `KEEL_CAPTURE_${family.toUpperCase()}_SOURCE`
    const source = choose(process.env[variable], join(home, `.keel/testers/${family}/src`))
    if (!source) throw Error(`pinned ${family} source and build dependencies are unavailable; set ${variable} to the clean pinned source`)
    if ([output,output+'.bundle',output+'.json',output+'.exe',output+'.exe.json'].some(existsSync)) throw Error('output exists; choose a new capture tester path')
    mkdirSync(dirname(output), {recursive:true})
    buildStage = mkdtempSync(join(dirname(output), '.keel-tester-'))
    const builtPath = join(buildStage, family === 'pcsx2' ? 'bundle' : family === 'xenia' ? 'core.exe' : 'core')
    const built = spawnSync(process.platform === 'win32' ? 'python' : 'python3', [join(here,family,'setup.py'), resolve(source), builtPath], {encoding:'utf8',timeout:1800000,maxBuffer:16*1024*1024})
    if (built.error || built.status !== 0) throw Error(`${family} setup failed: ${built.error?.message || built.stdout.slice(-2000) || built.stderr.slice(-2000) || built.status}`)
    const info = JSON.parse(built.stdout.trim().split('\n').at(-1))
    if (!info.ok || info.schema !== `keel-${family}-capture@1`) throw Error(`${family} setup returned an invalid receipt`)
    const created=[]
    const link = (from,to) => { linkSync(from,to); created.push(to) }
    const linkTree = (from,to) => { mkdirSync(to); created.push(to); for (const file of readdirSync(from,{withFileTypes:true})) { if (file.isDirectory()) linkTree(join(from,file.name),join(to,file.name)); else if (file.isFile()) link(join(from,file.name),join(to,file.name)); else throw Error('unsupported tester resource') } }
    try {
      if (family === 'pcsx2') { linkTree(builtPath,output+'.bundle'); link(join(output+'.bundle','pcsx2-gsrunner'),output) }
      else if (family === 'xenia') { link(builtPath,output+'.exe'); link(builtPath+'.json',output+'.exe.json'); link(builtPath,output) }
      else { link(builtPath+'.json',output+'.json'); link(builtPath,output) }
    } catch (e) { for (const path of created.reverse()) rmSync(path,{recursive:true,force:true}); throw e }
    result.ok = true; result.tester = resolve(output); result.coreSource = resolve(source); result.version = info.schema
  } else {
  let src = family === 'sameboy' ? choose(process.env.KEEL_CAPTURE_SAMEBOY_SOURCE, join(home,'.keel/testers/sameboy-tester/src'))
    : family === 'mgba' ? choose(process.env.KEEL_CAPTURE_MGBA_SOURCE, join(home,'.keel/testers/mgba-tester/src'), '/root/work/tools/t16/mgba')
    : family === 'rpcs3' ? choose(process.env.KEEL_CAPTURE_RPCS3_SOURCE, join(home,'.keel/testers/rpcs3/src'))
    : family === 'cemu' ? choose(process.env.KEEL_CAPTURE_CEMU_SOURCE, join(home,'.keel/testers/cemu/src'))
    : family === 'flycast' ? choose(process.env.KEEL_CAPTURE_FLYCAST_SOURCE, join(home,'.keel/testers/flycast/src'), '/root/work/tools/fg/flycast')
    : family === 'azahar' ? choose(process.env.KEEL_CAPTURE_AZAHAR_SOURCE, join(home,'.keel/testers/azahar/src'), '/root/work/tools/fg/azahar')
    : family === 'dolphin' ? choose(process.env.KEEL_CAPTURE_DOLPHIN_SOURCE, join(home,'.keel/testers/dolphin/src'), '/root/work/tools/fg/dolphin')
    : family === 'ppsspp' ? choose(process.env.KEEL_CAPTURE_PPSSPP_SOURCE, join(home,'.keel/testers/ppsspp/src'), '/root/work/tools/fg/ppsspp')
    : family === 'melonds' ? choose(process.env.KEEL_CAPTURE_MELONDS_SOURCE, join(home,'.keel/testers/melonds-tester/src'), '/root/work/tools/melonds')
    : choose(process.env.KEEL_CAPTURE_ARES_SOURCE, join(home,'.keel/testers/ares16-tester/src'), '/root/work/tools/ares')
  if (src && family === 'sameboy' && !existsSync(join(src,'build/obj/Core'))) src = undefined
  if (src && family === 'mgba' && !existsSync(join(src,'build/libmgba.a'))) src = undefined
  mkdirSync(dirname(output), { recursive: true })
  if (existsSync(output) || (['cemu','rpcs3'].includes(family) && (existsSync(output + '.libs') || (family === 'rpcs3' && existsSync(output + '.resources'))))) throw Error('output exists; choose a new capture tester path')
  const disk = statfsSync(dirname(output)), free = Number(disk.bavail) * Number(disk.bsize)
  const floor = (process.platform === 'darwin' ? 30 : 3) * 1024 ** 3
  if (free < floor) throw Error(`insufficient free space for capture tester setup: ${free} bytes`)
  if (!src && ['sameboy','mgba'].includes(family)) {
    stage = mkdtempSync(join(dirname(output), '.keel-core-'))
    const pins = family === 'sameboy' ? ['https://github.com/LIJI32/SameBoy/archive/refs/tags/v1.0.4.tar.gz','5786552a51e3d1d26d768eec65485b5e8bebd4dc295fbd6194026edec1b7d474'] : ['https://github.com/mgba-emu/mgba/archive/refs/tags/0.10.5.tar.gz','91d6fbd32abcbdf030d58d3f562de25ebbc9d56040d513ff8e5c19bee9dacf14']
    const archive = join(stage,'source.tar.gz'); src = join(stage,'src'); mkdirSync(src)
    const call = (bin,args) => { const p=spawnSync(bin,args,{encoding:'utf8',timeout:900000,maxBuffer:4*1024*1024}); if(p.error || p.status !== 0) throw Error(`${bin} failed: ${p.error?.message || p.stderr.slice(-1200) || p.status}`) }
    call('curl',['-fsSL',pins[0],'-o',archive])
    if(createHash('sha256').update(readFileSync(archive)).digest('hex') !== pins[1]) throw Error('pinned emulator source SHA-256 mismatch')
    call('tar',['-xzf',archive,'-C',src,'--strip-components=1'])
    if(family === 'sameboy') call('make',['-C',src,'-j2','build/bin/tester/sameboy_tester','CONF=release'])
    else {
      call('cmake',['-S',src,'-B',join(src,'build'),'-DBUILD_QT=OFF','-DBUILD_SDL=OFF','-DUSE_DEBUGGERS=OFF','-DBUILD_GL=OFF','-DBUILD_GLES2=OFF','-DBUILD_GLES3=OFF','-DM_CORE_GB=OFF','-DBUILD_STATIC=ON'])
      call('cmake',['--build',join(src,'build'),'--parallel','2'])
    }
    result.sourceArchive = 'sha256:' + pins[1]
  }
  if (!src) throw Error(`pinned ${family} source/core build is unavailable; set KEEL_CAPTURE_${family === 'melonds' ? 'MELONDS' : family === 'ppsspp' ? 'PPSSPP' : family === 'dolphin' ? 'DOLPHIN' : family === 'azahar' ? 'AZAHAR' : family === 'flycast' ? 'FLYCAST' : family === 'cemu' ? 'CEMU' : family === 'rpcs3' ? 'RPCS3' : 'ARES'}_SOURCE to its installed source directory`)
  let command, args
  buildStage = mkdtempSync(join(dirname(output), '.keel-tester-'))
  temp = join(buildStage, 'tester')
  if (family === 'sameboy' || family === 'mgba') {
    command = join(here, 'build-family.sh'); args = [family, src, temp]
  } else if (family === 'ares16') {
    const obj = choose(process.env.KEEL_CAPTURE_ARES16_OBJECTS, join(home,'.keel/testers/ares16-tester/obj'), '/root/work/tools/t16/ares16')
    if (!obj) throw Error('ares16 core objects are unavailable; set KEEL_CAPTURE_ARES16_OBJECTS')
    command = join(here,'build-ares16.sh'); args = [src,obj,temp]
  } else if (family === 'rpcs3') { command = join(here,'build-rpcs3.py'); args = [src, process.env.KEEL_CAPTURE_RPCS3_BUILD || join(src,'build'), temp, basename(output)] }
  else if (family === 'cemu') { command = join(here,'build-cemu.py'); args = [src, process.env.KEEL_CAPTURE_CEMU_BUILD || join(src,'build'), temp, basename(output)] }
  else if (family === 'flycast') { command = join(here,'build-flycast.py'); args = [src, process.env.KEEL_CAPTURE_FLYCAST_BUILD || join(src,'build'), temp] }
  else if (family === 'azahar') { command = join(here,'build-azahar.py'); args = [src, process.env.KEEL_CAPTURE_AZAHAR_BUILD || join(src,'build'), temp] }
  else if (family === 'dolphin') { command = join(here,'build-dolphin.py'); args = [src, process.env.KEEL_CAPTURE_DOLPHIN_BUILD || join(src,'build'), temp] }
  else if (family === 'ppsspp') { command = join(here,'build-ppsspp.py'); args = [src, process.env.KEEL_CAPTURE_PPSSPP_BUILD || join(src,'build'), temp] }
  else if (family === 'melonds') { command = join(here,'build-melonds.sh'); args = [src,temp] }
  else { command = join(here,'build-ares-n64.sh'); args = [src,temp] }
  const built = spawnSync(['ppsspp','dolphin','azahar','flycast','cemu','rpcs3'].includes(family) ? 'python3' : 'sh', [command,...args], { encoding:'utf8', timeout:300000, maxBuffer:1024*1024 })
  if (built.error || built.status !== 0) throw Error(`build failed: ${built.error?.message || built.stderr.slice(-2000) || built.status}`)
  const probe = spawnSync(temp,['--keel-capture-version'],{encoding:'utf8',timeout:5000,maxBuffer:4096})
  const probeVersion = family === 'rpcs3' ? probe.stdout.trim().split('\n').at(-1) : probe.stdout.trim()
  if (probe.error || probe.status !== 0 || probeVersion !== `keel-${family}-capture@${family === 'azahar' ? 3 : ['mgba', 'ares16', 'ares-n64', 'melonds', 'ppsspp', 'dolphin'].includes(family) ? 2 : 1}`) throw Error('new tester failed its version probe')
  const sidecars = []; let published = false
  const linkTree = (from,to) => { mkdirSync(to); for (const file of readdirSync(from,{withFileTypes:true})) { if (file.isDirectory()) linkTree(join(from,file.name),join(to,file.name)); else if (file.isFile()) linkSync(join(from,file.name),join(to,file.name)); else throw Error('unsupported tester resource') } }
  try {
    for (const suffix of family === 'rpcs3' ? ['.libs','.resources'] : family === 'cemu' ? ['.libs'] : []) {
      const from = join(buildStage, basename(output) + suffix), to = output + suffix
      mkdirSync(to); sidecars.push(to)
      for (const file of readdirSync(from,{withFileTypes:true})) { if (file.isDirectory()) linkTree(join(from,file.name),join(to,file.name)); else if (file.isFile()) linkSync(join(from,file.name),join(to,file.name)); else throw Error('unsupported tester resource') }
    }
    linkSync(temp,output); published = true; unlinkSync(temp); temp = undefined
  } catch (e) { if (published) unlinkSync(output); for (const dir of sidecars) rmSync(dir,{recursive:true,force:true}); throw e }
  result.ok = true; result.tester = resolve(output); result.coreSource = stage ? 'temporary verified source' : resolve(src); result.version = probeVersion
  }
} catch (e) { result.errors.push(e.message) }
finally { if (buildStage) rmSync(buildStage,{recursive:true,force:true}); if (stage) rmSync(stage,{recursive:true,force:true}) }
process.stdout.write(JSON.stringify(result)+'\n')
if (!result.ok) process.exitCode = 1
