// Real desktop editor link; build compiler/test/shapes/field.mol with --play for steam-mac.
// node compiler/test/cameras/native.mjs EXE compiler/test/shapes/field.level.json [EVIDENCE_DIR]
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { open } from '../../../native/platform/desktop/tools/editor_link.mjs'

const [exe, level, evidenceDir] = process.argv.slice(2)
if (!exe || !level || process.argv.length > 5) throw new Error('usage: node native.mjs EXE field.level.json [EVIDENCE_DIR]')
const evidence = []
const index = evidenceDir && join(resolve(evidenceDir), 'index.json')
if (index) {
  mkdirSync(resolve(evidenceDir), { recursive: true })
  writeFileSync(index, JSON.stringify({ frames: evidence }, null, 2) + '\n', { flag: 'wx' })
}
const root = mkdtempSync(join(tmpdir(), 'keel-camera-'))
const levelHash = () => createHash('sha256').update(readFileSync(level)).digest('hex')
const levelBefore = levelHash()
const apps = []
const json = (s) => JSON.parse(s.slice(s.indexOf('{')))
const pixels = (frame) => Buffer.from(frame.bytes.subarray(64))
const capture = (frame, tick, view) => {
  if (index) {
    assert.equal(frame.tick, tick)
    const length = 64 + frame.width * frame.height * 4
    assert.ok(frame.bytes.length >= length, 'complete frame')
    const file = `tick-${tick}-${view}.bin`
    writeFileSync(join(resolve(evidenceDir), file), frame.bytes.subarray(0, length), { flag: 'wx' })
    evidence.push({ file, view, width: frame.width, height: frame.height, tick: frame.tick, frame: frame.frame })
    writeFileSync(index, JSON.stringify({ frames: evidence }, null, 2) + '\n')
  }
  return pixels(frame)
}
const changed = (a, b) => !a.equals(b)
const start = async (name) => {
  const app = await open(resolve(exe), { frames: join(root, `${name}.frames`), args: ['--record'], env: { KEEL_NO_REPLAY: '1' } })
  apps.push(app)
  app.send('p 1')
  await app.go(0)
  return app
}
const say = (app, line, pattern) => app.ask(line, pattern, 30000)
const waitFrame = (app, count = 2) => app.until(app.frame().frame + count)
const step = async (app, target) => {
  while (app.frame().tick < target) {
    const before = app.frame().frame
    const next = app.frame().tick + 1
    app.send('n')
    await app.until(before, next)
  }
  assert.equal(app.frame().tick, target)
}
const state = async (app) => {
  const digest = await say(app, 'd', /^tick /)
  const objects = json(await say(app, 'objects', /^objects /))
  delete objects.frame
  return { digest, objects }
}
const camera = async (app, name, tick, paused = true) => {
  const result = json(await say(app, `cam use ${name}`, /^(cam \{|Refused )/))
  assert.equal(result.using, name)
  assert.equal(result.tick, tick)
  assert.equal(result.editing, false)
  assert.equal(result.paused, paused)
  assert.equal(result.selection, 'shape#tower')
  assert.equal(result.view_applied, true)
  return result
}
const exercise = async (app, tick) => {
  const before = await state(app)
  const game = capture(await waitFrame(app, 8), tick, 'game')
  await camera(app, 'editor', tick)
  assert.deepEqual(await state(app), before, 'editor choice changes state')
  const framed = json(await say(app, 'cam frame shape#tower', /^cam /))
  assert.equal(framed.from, 'triangles')
  const selected = json(await say(app, 'sel shape#tower', /^sel /))
  assert.equal(selected.object.id, 'shape#tower')
  assert.ok(selected.outlined > 0, 'selection is outlined')
  const pick = json(await say(app, '? 640 360', /^at /))
  assert.equal(pick.object, 'shape#tower', 'scene projection picks framed tower')
  const scene = capture(await waitFrame(app, 8), tick, 'framed-scene')
  await say(app, 'cam orbit 35 0', /^cam /)
  const moved = capture(await waitFrame(app, 12), tick, 'moved-scene')
  assert.ok(changed(scene, moved), 'orbit changes the scene pixels')
  assert.deepEqual(await state(app), before, 'camera movement changes state')
  await camera(app, 'game', tick)
  const restored = capture(await waitFrame(app, 12), tick, 'restored-game')
  assert.ok(!changed(game, restored), 'game picture is restored')
  assert.deepEqual(await state(app), before, 'return to game changes state')
}
try {
  const app = await start('candidate')
  const control = await start('control')
  const select = json(await say(app, 'sel shape#tower', /^sel /))
  assert.equal(select.object.id, 'shape#tower')
  await exercise(app, 0)
  await step(app, 12)
  await step(control, 12)
  assert.deepEqual(await state(app), await state(control), '12 ticks match an untouched world')
  await exercise(app, 12)
  await step(app, 13)
  await step(control, 13)
  assert.deepEqual(await state(app), await state(control), 'next tick matches untouched world')
  await camera(app, 'editor', 13)
  app.send('k 1 Right')
  app.send('c 0.5 0.5')
  await waitFrame(app, 3)
  await step(app, 14)
  await camera(app, 'game', 14)
  await step(app, 15) // A key held across the switch must not reach the game.
  app.send('k 0 Right')
  await waitFrame(app, 3)
  await step(app, 16)
  await step(control, 16)
  assert.deepEqual(await state(app), await state(control), 'scene input does not change the world')
  const tape = join(root, 'input.tape')
  await say(app, `w ${tape}`, /^(Saved|Couldn't save) the tape/)
  const lines = readFileSync(tape, 'utf8').split('\n')
  assert.ok(!lines.some((line) => line.startsWith('c ')), 'scene click must not enter the tape')
  assert.ok(lines.some((line) => line.startsWith('r ')), 'the tape contains ticks')
  assert.ok(lines.filter((line) => line.startsWith('r ')).every((line) => line.split(' ').slice(2).every((v) => Number(v) === 0)), 'scene keys must not enter the tape')
  app.send('p 0')
  let f = await waitFrame(app)
  const running = json(await say(app, 'cam use editor', /^(cam \{|Refused )/))
  assert.equal(running.using, 'editor')
  assert.equal(running.paused, false)
  assert.equal(running.editing, false)
  assert.equal(running.selection, 'shape#tower')
  assert.ok(running.tick >= f.tick)
  f = await waitFrame(app, 5)
  assert.ok(f.tick > running.tick, 'clock continues in editor camera')
  const game = json(await say(app, 'cam use game', /^(cam \{|Refused )/))
  assert.equal(game.using, 'game')
  assert.equal(game.paused, false)
  assert.equal(game.selection, 'shape#tower')
  assert.ok(game.tick >= running.tick)
  assert.equal(levelHash(), levelBefore, 'level bytes stay unchanged')
  console.log(`PASS native running camera: tick 0, 12, 16 and running; level sha256 ${levelBefore}`)
} finally {
  for (const app of apps) await app.close()
  rmSync(root, { recursive: true, force: true })
}
