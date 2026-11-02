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

// --- The release server: counts what it serves, and can stall halfway. ---

const hits = new Map()
const served = { 'fakekit.tar.gz': kit, 'faketester.tar.gz': tester, 'fakebig.tar.gz': big, 'fakekit2.tar.gz': kit2 }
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

// --- The real profiles: pins this machine can use, and nothing for another. ---

{
  const real = (id) => {
    const e = { ...process.env, KEEL_TOOLS_DIR: join(scratch, 'real'), HOME: home }
    delete e.KEEL_TARGETS_DIR
    delete e.GBDK_HOME
    return JSON.parse(spawnSync(bin, ['targets', '--json'], { encoding: 'utf8', env: e, cwd: compiler }).stdout).targets.find((t) => t.id === id)
  }
  const gbc = real('gbc')
  check('gbc pins GBDK and SameBoy', gbc.tools.map((t) => `${t.id}@${t.version}`).join() === 'gbdk-2020@4.5.0,sameboy-tester@1.0.4', JSON.stringify(gbc.tools))
  check('gbc installs here, with a size', gbc.installed === false && gbc.downloadBytes > 10e6 && gbc.downloadSizeKnown === true, JSON.stringify(gbc))
  const wiiu = real('wiiu')
  check('a PC tester reads as the PC\'s', process.platform === 'linux' || wiiu.tools.find((t) => t.id === 'cemu').state === 'elsewhere', JSON.stringify(wiiu.tools))
}

server.closeAllConnections()
server.close()
console.log(failed === 0 ? 'tools: all passed' : `tools: ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
