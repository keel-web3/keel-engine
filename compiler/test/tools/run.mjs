// `molten tools` against a release server on this machine, with small archives made here. Nothing leaves the machine.
// Usage: node compiler/test/tools/run.mjs --bin compiler/build/molten. Prints `pass  name` or `FAIL  name: why` a line.
import { spawn, spawnSync } from 'node:child_process'
import { createHash, randomBytes } from 'node:crypto'
import { existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { createServer } from 'node:http'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const compiler = resolve(here, '../..')
const args = process.argv.slice(2)
const bin = resolve(args[args.indexOf('--bin') + 1] ?? join(compiler, 'build/molten'))
const scratch = join(compiler, 'build/test/tools')
let failed = 0
const check = (name, condition, why = 'not as expected') => {
  if (condition) console.log(`pass  ${name}`)
  else { failed += 1; console.log(`FAIL  ${name}: ${String(why).replace(/\n/g, ' ').slice(0, 600)}`) }
}

rmSync(scratch, { recursive: true, force: true })
mkdirSync(scratch, { recursive: true })
// molten's own writes go to the activity log (M14): here, never the person's.
process.env.KEEL_ACTIVITY_DIR = join(scratch, 'activity')
const sha = (bytes) => createHash('sha256').update(bytes).digest('hex')

// --- Small archives, as a release would hold them. ---

function archive(name, files) {
  const dir = join(scratch, 'make', name)
  for (const [path, text] of Object.entries(files)) {
    mkdirSync(dirname(join(dir, name, path)), { recursive: true })
    writeFileSync(join(dir, name, path), text, { mode: 0o755 })
  }
  const out = join(scratch, 'release', `${name}.tar.gz`)
  mkdirSync(dirname(out), { recursive: true })
  const r = spawnSync('tar', ['-czf', out, '-C', dir, name])
  if (r.status !== 0) throw new Error(`tar: ${r.stderr}`)
  return readFileSync(out)
}
const kit = archive('fakekit', { 'bin/lcc': '#!/bin/sh\necho "fake lcc"\nexit 1\n', 'README': 'a toolchain\n' })
const tester = archive('faketester', { 'tester': '#!/bin/sh\necho tester\n' })
// Big enough, and random enough not to shrink, that a stalled half gets past curl's buffer and shows as progress.
const big = archive('fakebig', { 'tester': '#!/bin/sh\n', 'blob': randomBytes(400000) })
const kit2 = archive('fakekit2', { 'bin/lcc': '#!/bin/sh\nexit 1\n', 'NEW': 'version two\n' })
// A player as a Mac release holds one: an app bundle, its program inside. This one says what it was given.
const player = archive('fakeplayer', { 'Fake.app/Contents/MacOS/Fake': '#!/bin/sh\necho "played $*"\n', 'Fake.app/Contents/Info.plist': '<plist/>\n' })

// --- The release server: counts what it serves, and can stall halfway. ---

const hits = new Map()
const served = { 'fakekit.tar.gz': kit, 'faketester.tar.gz': tester, 'fakebig.tar.gz': big, 'fakekit2.tar.gz': kit2, 'fakeplayer.tar.gz': player }
let stall = true
const server = createServer((req, res) => {
  const [, kind, name] = req.url.split('/')
  hits.set(name, (hits.get(name) ?? 0) + 1)
  const body = served[name]
  if (!body) { res.writeHead(404).end(); return }
  res.writeHead(200, { 'content-length': body.length, 'content-type': 'application/octet-stream' })
  if (kind === 'slow' && stall) { res.write(body.subarray(0, body.length >> 1)); return }  // Then nothing more.
  res.end(body)
})
await new Promise((ok) => server.listen(0, '127.0.0.1', ok))
const port = server.address().port
const url = (name, kind = 'files') => `http://127.0.0.1:${port}/${kind}/${name}`

// --- Profiles of make-believe targets, in a folder of their own. ---

const targets = join(scratch, 'targets')
mkdirSync(targets, { recursive: true })
const file = (name, bytes, more = {}) => ({ url: url(name, more.kind), sha256: sha(bytes), bytes: bytes.length, unpack: 'tar.gz', strip: 1, ...more.file })
const toolchain = (files, more = {}) => ({ id: 'fakekit', role: 'toolchain', name: 'Fake kit', version: '1.0', env: 'FAKE_KIT_HOME', check: 'bin/lcc', assets: { unix: files }, ...more })
const testerTool = (files, more = {}) => ({ id: 'faketester', role: 'tester', name: 'Fake tester', version: '2', check: 'tester', build: 'echo built > built.txt', assets: { unix: files }, ...more })
function profile(id, tools, more = {}) {
  const p = { format: 'keel-target@1', id, label: `Fake ${id}`, route: 'offchain', generate: 'build', forms: ['native'], builder: 'gbdk', maxBytes: null, limits: [], judgedOn: [],
    class: 'tiles-8', lane: 'open', toolchain: { name: 'Fake kit', host: 'here' }, tester: 'sameboy', proven: [], tools, ...more }
  writeFileSync(join(targets, `${id}.json`), JSON.stringify(p, null, 2))
}
profile('fake', [toolchain([file('fakekit.tar.gz', kit)]), testerTool([file('faketester.tar.gz', tester)])])
profile('fakebad', [toolchain([{ ...file('fakekit.tar.gz', kit), sha256: '0'.repeat(64) }], { id: 'fakebadkit' })])
profile('fakeslow', [testerTool([file('fakebig.tar.gz', big, { kind: 'slow' })], { id: 'fakeslow' })])
profile('fakebios', [testerTool([file('faketester.tar.gz', tester)], { id: 'fakebiostester' })], { testerFiles: ['fake/bios.bin'] })
profile('fakeelse', [testerTool([file('faketester.tar.gz', tester)], { id: 'fakeelse', host: 'pc-windows', assets: { 'windows-x64': [file('faketester.tar.gz', tester)] } })])
profile('fakegap', [{ id: 'fakegap', role: 'toolchain', name: 'Fake gap', version: '1', host: 'pc', gap: 'no sha256 is recorded for it' }])
profile('fakeplain', [toolchain([{ ...file('fakekit.tar.gz', kit), url: 'http://example.invalid/fakekit.tar.gz' }], { id: 'fakeplain' })])
const playerTool = (files, more = {}) => ({ id: 'fakeplayer', role: 'player', name: 'Fake player', version: '3', check: { 'windows-x64': 'fake.exe', unix: 'Fake.app/Contents/MacOS/Fake' }, assets: { unix: files }, ...more })
// Pins of their own, so the update below still sees fakekit 1.0 as pinned by nothing once `fake` moves on.
profile('fakeplay', [toolchain([file('fakekit.tar.gz', kit)], { id: 'fakeplaykit' }), testerTool([file('faketester.tar.gz', tester)], { id: 'fakeplaytester' }), playerTool([file('fakeplayer.tar.gz', player)])])
profile('fakeplayelse', [toolchain([file('fakekit.tar.gz', kit)], { id: 'fakeplaykit' }), playerTool([file('fakeplayer.tar.gz', player)], { id: 'fakeplayelse', assets: { 'windows-x64': [file('fakeplayer.tar.gz', player)] } })])
profile('fakelic', [], { lane: 'licensed', pack: 'fakepack', builder: 'none', class: 'modern-gpu' })
const pack = join(scratch, 'fakepack')
mkdirSync(pack, { recursive: true })
writeFileSync(join(pack, 'pack.json'), JSON.stringify({ format: 'keel-target-pack@1', id: 'fakepack', targets: ['fakelic.json'] }))
writeFileSync(join(pack, 'kit.tar.gz'), kit)
writeFileSync(join(pack, 'fakelic.json'), JSON.stringify({ format: 'keel-target@1', id: 'fakelic', label: 'Fake licensed', route: 'offchain', generate: 'build', forms: ['native'], builder: 'none',
  maxBytes: null, limits: [], judgedOn: [], class: 'modern-gpu', lane: 'licensed', pack: 'fakepack', toolchain: { name: 'Fake SDK', host: 'pack' }, tester: 'dev-kit', proven: [],
  tools: [{ id: 'fakesdk', role: 'toolchain', name: 'Fake SDK', version: '9', check: 'bin/lcc', assets: { unix: [{ url: 'pack:kit.tar.gz', sha256: sha(kit), bytes: kit.length, unpack: 'tar.gz', strip: 1 }] } }] }))

// --- molten, run without blocking the server. ---

const home = join(scratch, 'home')
const testers = join(scratch, 'testers')
function env(folder, more = {}) {
  const e = { ...process.env, HOME: home, KEEL_TARGETS_DIR: targets, KEEL_TESTERS_DIR: testers, KEEL_TOOLS_DIR: join(scratch, folder), ...more }
  for (const name of ['GBDK_HOME', 'FAKE_KIT_HOME', 'KEEL_TARGET_PACKS', 'KEEL_PRIVATE_DIR']) if (!(name in more)) delete e[name]
  return e
}
function molten(folder, argv, more = {}) {
  return new Promise((done) => {
    const child = spawn(bin, argv, { env: env(folder, more), cwd: scratch })
    let out = '', err = ''
    child.stdout.on('data', (d) => { out += d })
    child.stderr.on('data', (d) => { err += d })
    child.on('close', (code) => done({ code, out, err }))
  })
}
const lines = (text) => text.split('\n').filter(Boolean)
const events = (text) => lines(text).map((l) => { try { return JSON.parse(l) } catch { return { bad: l } } })
const row = async (folder, id, more) => JSON.parse((await molten(folder, ['targets', '--json'], more)).out).targets.find((t) => t.id === id)
const leftovers = (folder) => (existsSync(join(scratch, folder, '.partial')) ? readdirSync(join(scratch, folder, '.partial')) : [])

// --- What a target needs before anything is here: sizes, so the editor can show them. ---

{
  const before = await row('a', 'fake')
  check('targets says a target isn\'t installed yet', before.installed === false && before.tools.every((t) => t.state === 'missing'), JSON.stringify(before))
  check('targets says what the download comes to', before.downloadBytes === kit.length + tester.length && before.downloadSizeKnown === true, JSON.stringify(before))
  check('targets says the tester isn\'t ready', before.testerReady === false)
}

// --- The JSON stream: one object a line, in order, from plan to done. ---

{
  const r = await molten('a', ['tools', 'install', 'fake', '--json'])
  const all = events(r.out)
  check('install exits 0', r.code === 0, r.out + r.err)
  check('every line of the stream is JSON', all.length > 4 && all.every((e) => !e.bad && typeof e.event === 'string'), r.out)
  check('the stream opens with its plan', all[0]?.event === 'plan' && all[0].stream === 'keel-tools@1' && all[0].target === 'fake' && all[0].bytes === kit.length + tester.length && all[0].tools.length === 2, JSON.stringify(all[0]))
  check('the stream closes with done', all.at(-1)?.event === 'done' && all.at(-1).ok === true && all.at(-1).code === 0, JSON.stringify(all.at(-1)))
  const progress = all.filter((e) => e.event === 'progress')
  check('progress counts up to the total', progress.length >= 2 && progress.every((e) => e.done <= e.total && typeof e.tool === 'string') && progress.filter((e) => e.tool === 'fakekit').at(-1)?.done === kit.length, JSON.stringify(progress))
  check('each file is checked before it is unpacked', ['fakekit', 'faketester'].every((t) => {
    const at = (kind) => all.findIndex((e) => e.event === kind && e.tool === t)
    return at('download') < at('verify') && at('verify') < at('unpack') && at('unpack') < at('installed') && all[at('verify')].ok === true
  }), r.out)
  check('a build step runs where it unpacks', all.some((e) => e.event === 'build' && e.tool === 'faketester') && existsSync(join(scratch, 'a/faketester/2/built.txt')))
  check('tools land in the tools folder', existsSync(join(scratch, 'a/fakekit/1.0/bin/lcc')) && existsSync(join(scratch, 'a/fakekit/1.0/.keel-tool.json')))
  check('nothing is left half-done', leftovers('a').length === 0, leftovers('a').join(', '))
  const after = await row('a', 'fake')
  check('targets says it\'s installed', after.installed === true && after.downloadBytes === 0 && after.testerReady === true && after.tools.find((t) => t.role === 'tester').dir === join(scratch, 'a/faketester/2'), JSON.stringify(after))
  const again = await molten('a', ['tools', 'install', 'fake', '--json'])
  check('a second install fetches nothing', again.code === 0 && events(again.out).filter((e) => e.event === 'skip' && e.state === 'installed').length === 2 && hits.get('fakekit.tar.gz') === 1, again.out)
  const logged = existsSync(join(scratch, 'activity')) ? readdirSync(join(scratch, 'activity')).flatMap((f) => lines(readFileSync(join(scratch, 'activity', f), 'utf8'))).map((l) => JSON.parse(l)) : []
  const installs = logged.filter((l) => l.kind === 'run' && l.text === 'tools install fake')
  check('an install says so in the activity log, with the tools folder', installs.length === 2 && installs.every((l) => JSON.stringify(l.files) === '["a"]' && l.cwd.endsWith('build/test/tools')), JSON.stringify(logged).slice(0, 600))
  const listed = JSON.parse((await molten('a', ['tools', 'list', '--json'])).out)
  check('list shows what\'s installed and for what', listed.tools.length === 2 && listed.tools.find((t) => t.id === 'fakekit').usedBy.includes('fake'), JSON.stringify(listed))
  const text = await molten('a', ['tools', 'list', 'fake'])
  check('list reads for people too', text.code === 0 && text.out.includes('fakekit') && text.out.includes('installed'), text.out)
}

// --- A build installs its toolchain on first use, and only then. ---

{
  hits.clear()
  const entry = join(scratch, 'missing.mol')
  const first = await molten('b', ['build', '--target', 'fake', entry, '-o', join(scratch, 'out-b')])
  check('a first build installs the toolchain, with progress', hits.get('fakekit.tar.gz') === 1 && /installing into/.test(first.err) && /sha256 matches/.test(first.err) && existsSync(join(scratch, 'b/fakekit/1.0/bin/lcc')), first.err)
  check('a build installs only its toolchain', !hits.has('faketester.tar.gz') && !existsSync(join(scratch, 'b/faketester')))
  check('then the builder finds it', !/isn't at/.test(first.out + first.err), first.out + first.err)
  const json = await molten('b3', ['build', '--target', 'fake', entry, '-o', join(scratch, 'out-b3'), '--json'])
  check('with --json, progress streams on stderr', events(json.err).some((e) => e.event === 'installed' && e.tool === 'fakekit') && events(json.err).every((e) => !e.bad), json.err)
  check('and the build\'s own output stays one JSON object', (() => { try { JSON.parse(json.out); return true } catch { return false } })(), json.out)
  const second = await molten('b', ['build', '--target', 'fake', entry, '-o', join(scratch, 'out-b'), '--json'])
  check('a second build doesn\'t download again', hits.get('fakekit.tar.gz') === 2 && !events(second.err).some((e) => e.event === 'download') && !/isn't at/.test(second.out), second.err + second.out)
  const own = await molten('b2', ['build', '--target', 'fake', entry, '-o', join(scratch, 'out-b2'), '--json'], { FAKE_KIT_HOME: join(scratch, 'elsewhere') })
  check('a tool\'s own env stops the install', hits.get('fakekit.tar.gz') === 2 && !existsSync(join(scratch, 'b2/fakekit')), own.err)
}

// --- A sha256 that doesn't match is refused, and nothing is unpacked. ---

{
  const r = await molten('c', ['tools', 'install', 'fakebad', '--json'])
  const err = events(r.out).find((e) => e.event === 'error')
  check('a sha256 mismatch fails the install', r.code === 1 && err?.kind === 'sha256' && err.message.includes('0'.repeat(64)), r.out)
  check('a sha256 mismatch says what it got', events(r.out).some((e) => e.event === 'verify' && e.ok === false && e.got === sha(kit)), r.out)
  check('a refused download leaves nothing', !existsSync(join(scratch, 'c/fakebadkit')) && leftovers('c').length === 0, leftovers('c').join(', '))
  check('a refused tool isn\'t installed', (await row('c', 'fakebad')).installed === false)
  const text = await molten('c', ['tools', 'install', 'fakebad'])
  check('people read the mismatch too', text.code === 1 && /sha256/.test(text.out), text.out)
}

// --- An install stopped halfway never counts, and the next one starts clean. ---

{
  const child = spawn(bin, ['tools', 'install', 'fakeslow', '--json'], { env: env('d'), cwd: scratch, detached: true })
  const pid = child.pid
  let out = ''
  const exited = new Promise((ok) => child.on('close', ok))
  await new Promise((ok, no) => {
    const timer = setTimeout(() => no(new Error('no progress in 20 s')), 20000)
    child.stdout.on('data', (d) => {
      out += d
      if (events(out).some((e) => e.event === 'progress' && e.done > 0)) { clearTimeout(timer); ok() }
    })
  }).catch((e) => check('a slow download shows progress', false, e.message + out))
  process.kill(-pid, 'SIGKILL')  // molten and the curl it started: the group this test made.
  await exited
  check('a stopped install had started', events(out).some((e) => e.event === 'progress' && e.done > 0), out)
  const state = JSON.parse((await molten('d', ['tools', 'list', 'fakeslow', '--json'])).out).tools[0]
  check('a stopped install isn\'t installed', state.state === 'missing' && !existsSync(join(scratch, 'd/fakeslow')), JSON.stringify(state))
  check('targets agrees', (await row('d', 'fakeslow')).installed === false)
  stall = false
  const again = await molten('d', ['tools', 'install', 'fakeslow', '--json'])
  check('the next install finishes', again.code === 0 && existsSync(join(scratch, 'd/fakeslow/2/blob')), again.out)
  check('and clears what the stopped one left', leftovers('d').length === 0, leftovers('d').join(', '))
}

// --- remove and update. ---

{
  const r = await molten('a', ['tools', 'remove', 'fake', '--json'])
  check('remove takes a target\'s tools away', r.code === 0 && events(r.out).filter((e) => e.event === 'removed').length === 2 && !existsSync(join(scratch, 'a/fakekit')) && !existsSync(join(scratch, 'a/faketester')), r.out)
  check('after remove, it isn\'t installed', (await row('a', 'fake')).installed === false)
  await molten('e', ['tools', 'install', 'fake'])
  profile('fake', [toolchain([file('fakekit2.tar.gz', kit2)], { version: '1.1' }), testerTool([file('faketester.tar.gz', tester)])])
  check('a new pin shows as missing', (await row('e', 'fake')).tools.find((t) => t.id === 'fakekit').state === 'missing')
  const u = await molten('e', ['tools', 'update', '--json'])
  check('update installs the new pin and drops the old', u.code === 0 && existsSync(join(scratch, 'e/fakekit/1.1/NEW')) && !existsSync(join(scratch, 'e/fakekit/1.0')) && existsSync(join(scratch, 'e/faketester/2')), u.out)
  const all = await molten('e', ['tools', 'remove', '--json'])
  check('remove with no target clears the folder', all.code === 0 && !existsSync(join(scratch, 'e/fakekit')) && !existsSync(join(scratch, 'e/faketester')), all.out)
}

// --- Owner files: the target stops, names the file and the folder, and never reads it. ---

{
  hits.clear()
  const r = await molten('f', ['tools', 'install', 'fakebios', '--json'])
  const ask = events(r.out).find((e) => e.event === 'needs-file')
  check('an owner-file target stops and asks', r.code === 3 && ask?.file === 'fake/bios.bin' && ask.folder === testers && ask.message.includes(join(testers, 'fake/bios.bin')) && /never downloads/.test(ask.message), r.out)
  check('it fetches nothing for that tester', !hits.has('faketester.tar.gz') && !existsSync(join(scratch, 'f/fakebiostester')))
  const text = await molten('f', ['tools', 'install', 'fakebios'])
  check('people read which file and where', text.code === 3 && text.out.includes('fake/bios.bin') && text.out.includes(testers), text.out)
  const secret = 'OWNER-BIOS-BYTES-' + Date.now()
  mkdirSync(join(testers, 'fake'), { recursive: true })
  writeFileSync(join(testers, 'fake/bios.bin'), secret)
  const ok = await molten('f', ['tools', 'install', 'fakebios', '--json'])
  check('with the file there, it installs', ok.code === 0 && existsSync(join(scratch, 'f/fakebiostester/2/tester')), ok.out)
  const seen = ok.out + ok.err + (await molten('f', ['targets', '--json'])).out + (await molten('f', ['tools', 'list', 'fakebios', '--json'])).out
  check('the file\'s contents and digest never show', !seen.includes(secret) && !seen.includes(sha(secret)))
  check('then its tester is ready', (await row('f', 'fakebios')).testerReady === true)
  rmSync(join(testers, 'fake'), { recursive: true, force: true })
}

// --- Another machine's tools, gaps, plain http and licensed packs. ---

{
  const r = await molten('g', ['tools', 'install', 'fakeelse', '--json'])
  const skip = events(r.out).find((e) => e.event === 'skip')
  check('a tool for another machine says so', r.code === 2 && skip?.state === 'elsewhere' && /pinned for windows-x64/.test(skip.why) && /Windows side/.test(skip.why), r.out)
  check('and installs nothing here', !existsSync(join(scratch, 'g/fakeelse')))
  check('targets shows nothing to install here', (await row('g', 'fakeelse')).installed === null)
  const gap = await molten('g', ['tools', 'install', 'fakegap', '--json'])
  check('a gap says why it has no pin', gap.code === 2 && events(gap.out).some((e) => e.event === 'skip' && e.state === 'unpinned' && e.why === 'no sha256 is recorded for it'), gap.out)
  const plain = await molten('g', ['tools', 'install', 'fakeplain', '--json'])
  check('a plain http URL off this machine is refused', plain.code === 1 && events(plain.out).some((e) => e.event === 'error' && e.kind === 'url'), plain.out)
  const locked = await molten('g', ['tools', 'install', 'fakelic', '--json'])
  check('a licensed target without its pack says what\'s missing', locked.code === 4 && events(locked.out).some((e) => e.event === 'error' && e.kind === 'locked' && /fakepack/.test(e.message)), locked.out)
  const opened = await molten('g', ['tools', 'install', 'fakelic', '--json'], { KEEL_TARGET_PACKS: pack })
  check('with its pack, it installs from the pack', opened.code === 0 && existsSync(join(scratch, 'g/fakesdk/9/bin/lcc')), opened.out)
}

// --- A player: an emulator a person plays the ROM in. Listed with the rest, never needed to build or test. ---

{
  hits.clear()
  const before = await row('p', 'fakeplay')
  const listed = (r) => r.tools.find((t) => t.role === 'player')
  check('targets lists the player with the rest', listed(before)?.id === 'fakeplayer' && listed(before).name === 'Fake player' && listed(before).version === '3' && listed(before).state === 'missing' && listed(before).bytes === player.length && listed(before).exe === undefined, JSON.stringify(before.tools))
  check('a missing player isn\'t counted in what a target needs', before.installed === false && before.downloadBytes === kit.length + tester.length, JSON.stringify(before))
  const r = await molten('p', ['tools', 'install', 'fakeplay', '--json'])
  const plan = events(r.out)[0]
  check('install takes the toolchain and tester, not the player', r.code === 0 && plan.tools.length === 2 && plan.tools.every((t) => t.role !== 'player') && !hits.has('fakeplayer.tar.gz') && !existsSync(join(scratch, 'p/fakeplayer')), r.out)
  const built = await row('p', 'fakeplay')
  check('a target is installed with no player', built.installed === true && built.downloadBytes === 0 && built.testerReady === true && listed(built).state === 'missing', JSON.stringify(built))
  const u = await molten('p', ['tools', 'update', 'fakeplay', '--json'])
  check('update installs no player nobody installed', u.code === 0 && !hits.has('fakeplayer.tar.gz') && !existsSync(join(scratch, 'p/fakeplayer')), u.out)
  const b = await molten('p', ['build', '--target', 'fakeplay', join(scratch, 'missing.mol'), '-o', join(scratch, 'out-p')])
  check('a build never installs the player', !hits.has('fakeplayer.tar.gz') && !existsSync(join(scratch, 'p/fakeplayer')), b.err)
  const p = await molten('p', ['tools', 'install', 'fakeplay', '--role', 'player', '--json'])
  const exe = join(scratch, 'p/fakeplayer/3/Fake.app/Contents/MacOS/Fake')
  check('--role player installs the player alone', p.code === 0 && events(p.out)[0].tools.length === 1 && events(p.out).some((e) => e.event === 'installed' && e.tool === 'fakeplayer' && e.role === 'player') && existsSync(exe) && hits.get('fakekit.tar.gz') === 1, p.out)
  const after = await row('p', 'fakeplay')
  check('targets gives the installed player\'s program to launch', listed(after).state === 'installed' && listed(after).exe === exe && listed(after).dir === join(scratch, 'p/fakeplayer/3'), JSON.stringify(listed(after)))
  const list = JSON.parse((await molten('p', ['tools', 'list', 'fakeplay', '--json'])).out).tools.find((t) => t.role === 'player')
  check('tools list gives it too', list?.exe === exe && list.state === 'installed' && list.bytes === player.length, JSON.stringify(list))
  check('a check by platform falls back to unix', !JSON.stringify(after).includes('fake.exe'))
  const bad = await molten('p', ['tools', 'install', 'fakeplay', '--role', 'emulator', '--json'])
  check('an unknown role is refused', bad.code !== 0 && /--role is toolchain, tester or player/.test(bad.out), bad.out)
  const other = await molten('p', ['tools', 'install', 'fakeplayelse', '--role', 'player', '--json'])
  check('a player pinned for another machine says so, and its target still installs', other.code === 2 && events(other.out).some((e) => e.event === 'skip' && e.state === 'elsewhere') &&
    (await molten('p', ['tools', 'install', 'fakeplayelse', '--json'])).code === 0 && (await row('p', 'fakeplayelse')).installed === true, other.out)

  // molten play: the player becomes the process, with the ROM.
  const rom = join(scratch, 'game.gbc')
  writeFileSync(rom, 'ROM')
  const played = await molten('p', ['play', 'fakeplay', rom])
  check('play launches the installed player with the ROM', played.code === 0 && played.out.trim() === `played ${rom}` && /playing/.test(played.err), played.out + played.err)
  hits.clear()
  const first = await molten('p2', ['play', 'fakeplay', rom, '--json'])
  check('play installs the player on first use, and only it', first.code === 0 && first.out.trim() === `played ${rom}` && hits.get('fakeplayer.tar.gz') === 1 && !hits.has('fakekit.tar.gz') &&
    events(first.err).some((e) => e.event === 'installed' && e.tool === 'fakeplayer') && events(first.err).some((e) => e.event === 'play' && e.exe === join(scratch, 'p2/fakeplayer/3/Fake.app/Contents/MacOS/Fake')), first.out + first.err)
  const noRom = await molten('p', ['play', 'fakeplay', join(scratch, 'nothing.gbc'), '--json'])
  check('play with no ROM says so', noRom.code !== 0 && /MOL0603/.test(noRom.out), noRom.out)
  const none = await molten('p', ['play', 'fake', rom, '--json'])
  check('play on a target with no player says so', none.code !== 0 && /pins no player/.test(none.out), none.out)
  const away = await molten('p', ['play', 'fakeplayelse', rom, '--json'])
  check('play with a player for another machine says where it runs', away.code !== 0 && /pinned for windows-x64/.test(away.out), away.out)
  const gone = await molten('p', ['tools', 'remove', 'fakeplay', '--json'])
  check('remove takes the player too', gone.code === 0 && !existsSync(join(scratch, 'p/fakeplayer')), gone.out)
}

// --- Play in the viewport: a tester's live mode, which `molten play T ROM --frames FILE` runs in place of the player. ---

{
  // A live program as a tester's build leaves it: this one says what it was given.
  const live = archive('fakelive', { 'tester': '#!/bin/sh\necho tester\n', 'live': '#!/bin/sh\necho "live $*"\n' })
  served['fakelive.tar.gz'] = live
  profile('fakeview', [testerTool([file('fakelive.tar.gz', live)], { id: 'fakeviewtester', live: 'live' }), playerTool([file('fakeplayer.tar.gz', player)], { id: 'fakeviewplayer' })])
  const view = await row('v', 'fakeview')
  check('a tester with a live mode that runs here plays in the viewport', view.viewport === true && !('viewportWhy' in view), JSON.stringify(view))
  const plain = await row('v', 'fakeplay')
  check('a tester with no live mode doesn\'t, and says so', plain.viewport === false && /the tester has no live mode yet/.test(plain.viewportWhy), JSON.stringify(plain))
  const away = await row('v', 'fakeelse')
  check('a tester pinned for another machine doesn\'t, and says so', away.viewport === false && /^no tester pin for this platform: .*pinned for windows-x64/.test(away.viewportWhy), away.viewportWhy)
  const none = await row('v', 'fakegap')
  check('a target with no tester pin doesn\'t, and says so', none.viewport === false && /^no tester pin for this platform/.test(none.viewportWhy), none.viewportWhy)

  const rom = join(scratch, 'view', 'game.gbc')
  mkdirSync(dirname(rom), { recursive: true })
  writeFileSync(rom, 'ROM')
  writeFileSync(join(scratch, 'view', 'game.c'), '#define MOLTEN_SEED 9UL\nint x;\n')
  const frames = join(scratch, 'view', 'frames')
  const first = await molten('v', ['play', 'fakeview', rom, '--frames', frames, '--json'])
  const said = `live --frames ${frames} --target fakeview --sha256 ${sha(Buffer.from('ROM'))} --seed 9 ${rom}`
  check('play --frames installs the tester and runs its live mode with the ROM', first.code === 0 && first.out.trim() === said && hits.get('fakelive.tar.gz') === 1 &&
    events(first.err).some((e) => e.event === 'play' && e.frames === frames && e.exe === join(scratch, 'v/fakeviewtester/2/live')), first.out + first.err)
  check('and the player isn\'t fetched for it', !existsSync(join(scratch, 'v/fakeviewplayer')))
  const listed = (await row('v', 'fakeview')).tools.find((t) => t.role === 'tester')
  check('targets gives the installed tester\'s live program', listed.state === 'installed' && listed.live === join(scratch, 'v/fakeviewtester/2/live'), JSON.stringify(listed))
  const entry = join(scratch, 'view', 'game.mol')
  writeFileSync(entry, 'module game\n')
  const withEntry = await molten('v', ['play', 'fakeview', rom, '--frames', frames, '--entry', entry])
  check('--entry hands the live mode this molten and the game, for digests and tapes', withEntry.code === 0 && withEntry.out.trim() === `live --frames ${frames} --target fakeview --sha256 ${sha(Buffer.from('ROM'))} --seed 9 --molten ${bin} --entry ${entry} ${rom}`, withEntry.out + withEntry.err)
  const windowed = await molten('v', ['play', 'fakeview', rom])
  check('with no --frames it\'s the player\'s window, as before', windowed.code === 0 && windowed.out.trim() === `played ${rom}`, windowed.out + windowed.err)
  const loose = await molten('v', ['play', 'fakeview', rom, '--entry', entry, '--json'])
  check('--entry with no --frames is refused', loose.code !== 0 && /--entry goes with --frames/.test(loose.out), loose.out)
  const noLive = await molten('v', ['play', 'fakeplay', rom, '--frames', frames, '--json'])
  check('play --frames on a tester with no live mode says so', noLive.code !== 0 && /can't play in the viewport here: the tester has no live mode yet/.test(noLive.out), noLive.out)
  rmSync(join(scratch, 'v/fakeviewtester/2/live'))
  check('an install with no live program is stale', (await row('v', 'fakeview')).tools.find((t) => t.role === 'tester').state === 'stale')
  const again = await molten('v', ['play', 'fakeview', rom, '--frames', frames])
  check('and play --frames builds it again', again.code === 0 && again.out.trim() === said && hits.get('fakelive.tar.gz') === 2, again.out + again.err)
}

// --- A Mac disk image: attached out of sight, the app copied out whole. ---

if (process.platform === 'darwin') {
  const src = join(scratch, 'make', 'dmg')
  mkdirSync(join(src, 'Fake.app/Contents/MacOS'), { recursive: true })
  writeFileSync(join(src, 'Fake.app/Contents/MacOS/Fake'), '#!/bin/sh\necho "dmg $*"\n', { mode: 0o755 })
  writeFileSync(join(src, 'README'), 'not taken\n')
  const dmgFile = join(scratch, 'release', 'fake.dmg')
  const made = spawnSync('hdiutil', ['create', '-quiet', '-srcfolder', src, '-format', 'UDZO', '-ov', dmgFile])
  if (made.status === 0) {
    const dmg = readFileSync(dmgFile)
    served['fake.dmg'] = dmg
    profile('fakedmg', [playerTool([{ url: url('fake.dmg'), sha256: sha(dmg), bytes: dmg.length, unpack: 'dmg', pick: ['Fake.app'] }], { id: 'fakedmg' })])
    const r = await molten('q', ['tools', 'install', 'fakedmg', '--role', 'player', '--json'])
    check('a dmg unpacks what it picks', r.code === 0 && existsSync(join(scratch, 'q/fakedmg/3/Fake.app/Contents/MacOS/Fake')) && !existsSync(join(scratch, 'q/fakedmg/3/README')), r.out)
    check('and leaves nothing mounted', !spawnSync('hdiutil', ['info'], { encoding: 'utf8' }).stdout.includes(join(scratch, 'q')) && leftovers('q').length === 0, leftovers('q').join(', '))
  } else check('hdiutil makes a test image', false, String(made.stderr))
}

// --- The real profiles: pins this machine can use, and nothing for another. ---

{
  const real = (id) => {
    const e = { ...process.env, KEEL_TOOLS_DIR: join(scratch, 'real'), HOME: home }
    delete e.KEEL_TARGETS_DIR
    delete e.GBDK_HOME
    return JSON.parse(spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: e, cwd: compiler }).stdout).targets.find((t) => t.id === id)
  }
  const gbc = real('gbc')
  check('gbc pins GBDK, the SameBoy tester and SameBoy to play in', gbc.tools.map((t) => `${t.id}@${t.version}:${t.role}`).join() === 'gbdk-2020@4.5.0:toolchain,sameboy-tester@1.0.4:tester,sameboy@1.0.4:player', JSON.stringify(gbc.tools))
  const build = gbc.tools.filter((t) => t.role !== 'player').reduce((n, t) => n + t.bytes, 0)
  check('gbc installs here, with a size, and its player isn\'t in it', gbc.installed === false && gbc.downloadBytes === build && gbc.downloadBytes > 10e6 && gbc.downloadSizeKnown === true, JSON.stringify(gbc))
  const sameboy = gbc.tools.find((t) => t.role === 'player')
  check('gbc\'s player is SameBoy\'s own Mac app here, and pinned for no Linux', process.platform === 'darwin' ? sameboy.state === 'missing' && sameboy.bytes === 4826893 : sameboy.state === 'elsewhere', JSON.stringify(sameboy))
  // One ares serves every machine it plays, so its pins match across their profiles.
  const players = Object.fromEntries(['gb', 'nes', 'sms', 'gg', 'md', 'snes', 'gba'].map((id) => [id, real(id).tools.find((t) => t.role === 'player')]))
  check('the tiles machines pin a player each', Object.entries(players).map(([id, p]) => `${id}:${p?.id}@${p?.version}`).join() === 'gb:sameboy@1.0.4,nes:ares@148,sms:ares@148,gg:ares@148,md:ares@148,snes:ares@148,gba:mgba@0.10.5', JSON.stringify(players))
  check('ares is the same pin on each', new Set(['nes', 'sms', 'gg', 'md', 'snes'].map((id) => JSON.stringify(players[id]))).size === 1)
  // Play in the viewport: gb and gbc, on SameBoy's live tester, and nothing else yet.
  const all = (() => {
    const e = { ...process.env, KEEL_TOOLS_DIR: join(scratch, 'real'), HOME: home }
    delete e.KEEL_TARGETS_DIR
    return JSON.parse(spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: e, cwd: compiler }).stdout).targets
  })()
  const viewing = all.filter((t) => t.viewport).map((t) => t.id).sort().join()
  check('only gb and gbc play in the viewport', viewing === (process.platform === 'win32' ? '' : 'gb,gbc') && all.every((t) => t.viewport === true || (t.viewport === false && t.viewportWhy.length > 0)), viewing)
  check('gba says why it doesn\'t', /the tester has no live mode yet/.test(all.find((t) => t.id === 'gba').viewportWhy) || /no tester pin for this platform/.test(all.find((t) => t.id === 'gba').viewportWhy), all.find((t) => t.id === 'gba').viewportWhy)
  const wiiu = real('wiiu')
  check('a PC tester reads as the PC\'s', process.platform === 'linux' || wiiu.tools.find((t) => t.id === 'cemu').state === 'elsewhere', JSON.stringify(wiiu.tools))
}

server.closeAllConnections()
server.close()
console.log(failed === 0 ? 'tools: all passed' : `tools: ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
