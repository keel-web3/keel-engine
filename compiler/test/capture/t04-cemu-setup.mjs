// Exercise automatic Cemu provisioning with no inherited dynamic-library path.
import { strict as assert } from 'node:assert'
import { createHash } from 'node:crypto'
import { spawn, spawnSync } from 'node:child_process'
import { accessSync, constants, existsSync, mkdtempSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'

const [molten, entry] = process.argv.slice(2).map(x => resolve(x))
const keep = process.env.T02_CEMU_SETUP_EVIDENCE
const root = keep ? resolve(keep) : mkdtempSync(join(tmpdir(), 'cemu automatic setup '))
const scope = join(root, 'scope'), testers = join(root, 'empty testers'), output = join(root, 'shot')
mkdirSync(scope, { recursive: true }); mkdirSync(testers, { recursive: true })
assert.deepEqual(readdirSync(testers), [])
const env = { ...process.env, TMPDIR: scope, KEEL_CAPTURE_TESTERS_DIR: testers }
delete env.LD_LIBRARY_PATH; delete env.DISPLAY; delete env.WAYLAND_DISPLAY
const hash = path => createHash('sha256').update(readFileSync(path)).digest('hex')
let stdout = '', stderr = '', probed
try {
  const child = spawn('timeout', ['--signal=TERM', '--kill-after=10s', '600s', molten, 'shot', entry, '--target', 'wiiu', '--at', '120', '-o', output, '--json'], { env })
  child.stdout.setEncoding('utf8'); child.stderr.setEncoding('utf8')
  child.stdout.on('data', text => { stdout += text }); child.stderr.on('data', text => { stderr += text })
  const timer = setInterval(() => {
    if (probed) return
    for (const dir of readdirSync(scope).filter(x => x.startsWith('molten-capture-'))) {
      const executable = join(scope, dir, 'cemu_capture')
      if (!existsSync(executable) || !existsSync(executable + '.libs')) continue
      try { accessSync(executable, constants.X_OK) } catch { continue }
      const version = spawnSync(executable, ['--keel-capture-version'], { env, encoding: 'utf8', timeout: 10000 })
      const ldd = spawnSync('ldd', [executable], { env, encoding: 'utf8', timeout: 10000 })
      probed = { version: version.stdout.trim(), versionStatus: version.status, ldd: ldd.stdout, lddStatus: ldd.status, tester: hash(executable) }
      break
    }
  }, 100)
  const code = await new Promise((resolve, reject) => { child.once('error', reject); child.once('close', resolve) })
  clearInterval(timer)
  writeFileSync(join(root, 'shot.json'), stdout); writeFileSync(join(root, 'shot.stderr'), stderr)
  if (probed) writeFileSync(join(root, 'provisioned.json'), JSON.stringify(probed, null, 2))
  assert.equal(code, 0, stderr + stdout)
  assert.ok(probed, 'automatic setup did not expose an owned tester to inspect')
  assert.equal(probed.versionStatus, 0); assert.equal(probed.version, 'keel-cemu-capture@1')
  assert.equal(probed.lddStatus, 0); assert.doesNotMatch(probed.ldd, /not found/)
  assert.match(probed.ldd, /cemu_capture\.libs\//)
  const result = JSON.parse(stdout)
  assert.equal(result.ok, true); assert.equal(result.route, 'cemu')
  assert.equal(result.tester, 'sha256:' + probed.tester)
  assert.equal(result.tickDomain, 'emulator-tv-presentation'); assert.equal(result.clock, 'cemu-host-system-time')
  assert.equal(result.width, 1920); assert.equal(result.height, 1080); assert.equal(result.sizeSource, 'tester-native')
  assert.equal(result.frames[0].tick, 120)
  assert.equal(hash(result.frames[0].path), '1abdab6723a36d1a05036d083484abecc5217ee7083f99aa44364567bdfa1d51', 'actual GX2 frame differs from the inspected fixture')
  assert.deepEqual(readdirSync(testers), [])
  assert.ok(!readdirSync(scope).some(x => x.startsWith('molten-capture-')), 'capture scratch remains')
  console.log('Automatic Cemu setup: clean library environment, bundled dependencies, real GX2 image and scratch cleanup pass')
  console.log(JSON.stringify({ rom: result.rom, tester: result.tester, frame: hash(result.frames[0].path) }))
} finally { if (!keep) rmSync(root, { recursive: true, force: true }) }
