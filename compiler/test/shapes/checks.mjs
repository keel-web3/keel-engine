// The editor's shapes in the running game (sprint/shapes-draw). run.mjs calls this with its check(); each part says what it
// proves. field.mol's level has a Crate and two shapes, tower and block, on 16 x 16. The desktop app's own pixels are
// desktop.mjs's, on a Mac with a GPU; here a stand-in host (shape_host.cpp) and a page's shape_view.js in node.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'

export default async function shapes({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'shapes')
  mkdirSync(dir, { recursive: true })
  for (const f of ['field.mol', 'field.level.json']) copyFileSync(join(here, 'shapes', f), join(dir, f))
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const level = join(dir, 'field.level.json')
  const canon = readFileSync(level, 'utf8')
  const edit = (op) => json(run('level', 'edit', 'field.level.json', JSON.stringify(op), '--entry', 'field.mol', '--json'))
  const standIn = (at) => {
    copyFileSync(join(here, 'shapes/shape_host.cpp'), join(at, 'shape_host.cpp'))
    return spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'shape_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: at })
  }
  const drive = (at, lines) => spawnSync(join(at, 'host'), [], { encoding: 'utf8', cwd: at, input: lines.join('\n') + '\n', env }).stdout.trim().split('\n')
  const replayDigest = (entry, engine = []) => {
    const file = join(dir, `run-${entry}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry, seed: 1, frames: 120, inputs: [] }))
    return json(run('replay', file, ...engine, '--json'))?.digest ?? null
  }

  check('shapes: the level with two shapes checks', json(run('level', 'check', 'field.level.json', '--entry', 'field.mol', '--json'))?.ok === true)

  // --- The play build: each shape a views line's row, a Scene object `shape#KEY` with origin level. ---
  const play = run('build', '--target', 'cpp', '--play', 'field.mol', '-o', join(dir, 'play'), '--json')
  const world = (() => { try { return readFileSync(join(dir, 'play/molten_world.hpp'), 'utf8') } catch { return '' } })()
  check('shapes: the play build gates each shape on the views line, in draw_shapes', play.status === 0 && /inline void draw_shapes\(\)/.test(world) && /if \(mol_view::on\(\d+, i\)\) level_draw_shape/.test(world), play.stdout.slice(0, 600) + play.stderr.slice(0, 600))
  const views = (() => { try { return JSON.parse(readFileSync(join(dir, 'play/views.json'), 'utf8')) } catch { return null } })()
  check('shapes: views.json lists the shapes\' line, table shape, at the level line', views?.lines?.some((l) => l.table === 'shape' && l.what === 'draw' && l.file === 'field.mol' && l.line === 3), JSON.stringify(views?.lines))
  const host = standIn(join(dir, 'play'))
  check('shapes: the stand-in host compiles with it', host.status === 0, host.stderr.slice(0, 1200))
  const said = drive(join(dir, 'play'), ['draw', 'objects', 'find shape#tower', 'find shape#nope', '? 50 50', '? 110 90', '? 2 150', 'sel shape#block', 'd'])
  check('shapes: each frame hands the app both shapes, at their level spots', said[0] === 'shape tower at 5 0 5' && said[1] === 'shape block at 11 0 9' && said[2] === 'drawn 2', said.join('\n'))
  const objects = JSON.parse(said[3]?.slice(8) ?? '{}')
  const tower = objects.objects?.find((o) => o.id === 'shape#tower')
  check('shapes: objects lists shape#tower and shape#block after the Crate', JSON.stringify(objects.objects?.map((o) => o.id)) === '["Crate#1","shape#tower","shape#block"]' && objects.count === 3, said[3])
  check('shapes: a shape\'s entry: kind shape, row, pos [x,0,y], key, at and node all origin level, with the level file and where it sets them', tower?.kind === 'shape' && tower.row === 0 && tower.name === 'tower' && JSON.stringify(tower.pos) === '[5,0,5]' &&
    tower.values?.key?.value === 'tower' && JSON.stringify(tower.values?.at?.value) === '[5,5]' && tower.values?.node?.value?.op === 'union' && Object.entries({ key: 'key', at: 'at', node: 'fields.node' }).every(([k, set]) => tower.values[k].origin === 'level' && tower.values[k].level === 'field.level.json' && tower.values[k].set === set), JSON.stringify(tower))
  check('shapes: keel_object_find finds shape#tower, and says why for one that isn\'t', /^found \d+ 0 \{"id": "shape#tower"/.test(said[4] ?? '') && said[5] === 'missing no object shape#nope is in the game at this tick: `objects` lists them', said.slice(4, 6).join('\n'))
  // An app that lays the level elsewhere says where (App::level_to_world): a shape's pos is there, its level values aren't moved.
  const laid = drive(join(dir, 'play'), ['world', 'objects', 'find shape#tower', 'draw'])
  const mapped = JSON.parse(laid[1]?.slice(8) ?? '{}').objects?.find((o) => o.id === 'shape#tower')
  check('shapes: with App::level_to_world, a shape\'s pos is where the app puts its level spot, and its at stays the level\'s', laid[0] === 'world' && JSON.stringify(mapped?.pos) === '[1010,7,-485]' && JSON.stringify(mapped?.values?.at?.value) === '[5,5]', laid.slice(0, 2).join('\n'))
  check('shapes: keel_object_find says the same pos, for cam frame, and the shapes handed to draw are still at the level spot', /"pos": \[1010,7,-485\]/.test(laid[2] ?? '') && laid[3] === 'shape tower at 5 0 5', laid.slice(2, 4).join('\n'))
  const pick = (line) => JSON.parse(line.replace(/^at \d+ \d+ /, ''))
  check('shapes: ? X Y on each says its id, with the shapes\' line and its row', pick(said[6]).object === 'shape#tower' && pick(said[6]).table === 'shape' && pick(said[6]).row === 0 && pick(said[7]).object === 'shape#block' && pick(said[7]).row === 1, said.slice(6, 8).join('\n'))
  check('shapes: and off them, nothing', pick(said[8]).table === null, said[8])
  check('shapes: sel shape#block outlines it, the box round its square', /^sel shape#block outlined \d+ box 105 85 114 94$/.test(said[9] ?? '') && Number(said[9].split(' ')[3]) > 20, said[9])

  // --- Digests: shapes are drawn, never played. A level with shapes plays as the same level without them, C++ and TS. ---
  const withShapes = [replayDigest('field.mol'), replayDigest('field.mol', ['--engine', 'ts'])]
  writeFileSync(join(dir, 'bare.mol'), readFileSync(join(dir, 'field.mol'), 'utf8').replace('field.level.json', 'bare.level.json'))
  const bare = JSON.parse(canon)
  bare.things = bare.things.filter((t) => t.kind !== 'shape')
  writeFileSync(join(dir, 'bare.level.json'), JSON.stringify(bare, null, 2) + '\n')
  const without = [replayDigest('bare.mol'), replayDigest('bare.mol', ['--engine', 'ts'])]
  check('shapes: a level with shapes plays to the same digest as without them, in C++ and in TS', withShapes[0] !== null && withShapes[0] === without[0] && withShapes[1] === without[1] && withShapes[0] === withShapes[1], JSON.stringify([withShapes, without]))
  check('shapes: and the play build\'s digest is that one too', said[10] === `tick 0 ${drive(join(dir, 'play'), ['d'])[0]?.split(' ')[2]}` && drive(join(dir, 'play'), ['n 120', 'd'])[0] === `tick 120 ${withShapes[0]}`, JSON.stringify([said[10], withShapes[0]]))

  // --- Live: a move, a delete and a place reach the running game with `level FILE`, with no rebuild. ---
  const moved = edit({ op: 'move', kind: 'shape', key: 'tower', at: [12, 3] })
  const live = drive(join(dir, 'play'), ['px 50 50', 'px 120 30', `level ${level}`, 'px 50 50', 'px 120 30', '? 120 30', 'find shape#tower', 'n 120', 'd'])
  const shade = live[0]?.split(' ')[3]
  check('shapes: a move is taken live, and the tower is drawn at the new spot, not the old', moved?.ok === true && live[2] === 'Took the level: it plays from tick 0 at the next g' && live[1] === 'px 120 30 000000' && live[3] === 'px 50 50 000000' && live[4] !== 'px 120 30 000000' && pick(live[5]).object === 'shape#tower' && /"pos": \[12,0,3\]/.test(live[6] ?? ''), JSON.stringify([moved, live, shade]))
  check('shapes: and it plays to the same digest', live[7] === `tick 120 ${withShapes[0]}`, live[7])
  edit({ op: 'delete', kind: 'shape', key: 'block' })
  edit({ op: 'place', kind: 'shape', key: 'dome', at: [4, 11], fields: { node: { shape: 'sphere', params: { radius: 1.2 } } } })
  const again = drive(join(dir, 'play'), [`level ${level}`, 'draw'])
  check('shapes: a delete and a place are taken live too', again[0] === 'Took the level: it plays from tick 0 at the next g' && JSON.stringify(again.slice(1).sort()) === JSON.stringify(['drawn 2', 'shape dome at 4 0 11', 'shape tower at 12 0 3']), again.join('\n'))
  writeFileSync(level, canon)
  // A play build of a level with no shapes takes the first one live: a play build always carries them.
  const bareBuild = run('build', '--target', 'cpp', '--play', 'bare.mol', '-o', join(dir, 'bare'), '--json')
  standIn(join(dir, 'bare'))
  const first = json(spawnSync(bin, ['level', 'edit', 'bare.level.json', JSON.stringify({ op: 'place', kind: 'shape', key: 'first', at: [8, 8], fields: { node: { shape: 'box' } } }), '--entry', 'bare.mol', '--json'], { encoding: 'utf8', cwd: dir, env }))
  const firstSaid = drive(join(dir, 'bare'), ['draw', `level ${join(dir, 'bare.level.json')}`, 'draw', 'objects'])
  check('shapes: a play build of a level with none takes the first one live, and lists it', bareBuild.status === 0 && first?.ok === true && firstSaid[0] === 'drawn 0' && firstSaid[1] === 'Took the level: it plays from tick 0 at the next g' && firstSaid[2] === 'shape first at 8 0 8' && /"id": "shape#first"/.test(firstSaid[4] ?? ''), JSON.stringify([first?.diagnostics, firstSaid]))
  writeFileSync(join(dir, 'bare.level.json'), JSON.stringify(bare, null, 2) + '\n')
  // A shipping build of a level with no shapes is as it was: no shapes code at all.
  const ship = run('build', '--target', 'cpp', 'bare.mol', '-o', join(dir, 'ship'), '--json')
  const shipWorld = (() => { try { return readFileSync(join(dir, 'ship/molten_world.hpp'), 'utf8') } catch { return '' } })()
  check('shapes: a shipping build of a level with no shapes has no shapes code', ship.status === 0 && shipWorld.length > 0 && !shipWorld.includes('MOLTEN_LEVEL_SHAPES') && !shipWorld.includes('draw_shapes'), ship.stdout.slice(0, 300))

  // --- The page: a browser build carries @keel-engine/shapes and shape_view.js, and the plain view draws the shapes. ---
  const web = run('build', '--target', 'browser', '--play', 'field.mol', '-o', join(dir, 'web'), '--json')
  const webHost = (() => { try { return readFileSync(join(dir, 'web/host.js'), 'utf8') } catch { return '' } })()
  check('shapes: the browser build puts shapes/ and shape_view.js beside the page, and its host draws them', web.status === 0 && existsSync(join(dir, 'web/shapes/index.js')) && existsSync(join(dir, 'web/shape_view.js')) && webHost.includes("import { ShapeView } from './shape_view.js'"), web.stdout.slice(0, 400) + web.stderr.slice(0, 400))
  const shipWeb = run('build', '--target', 'browser', 'bare.mol', '-o', join(dir, 'shipweb'), '--json')
  check('shapes: a shipping browser build of a level with none has neither', shipWeb.status === 0 && !existsSync(join(dir, 'shipweb/shapes')) && !existsSync(join(dir, 'shipweb/shape_view.js')) && !readFileSync(join(dir, 'shipweb/host.js'), 'utf8').includes('ShapeView'))
  try {
    const built = await import(pathToFileURL(join(dir, 'web/game.js')).href)
    const { new_game } = await import(pathToFileURL(join(dir, 'web/molten.js')).href)
    const { ShapeView } = await import(pathToFileURL(join(dir, 'web/shape_view.js')).href)
    const view = new ShapeView()
    built.host.draw_shape = (key, at, node) => view.add(key, at, node)
    const W = 320, H = 180
    const cam = ShapeView.overview(...built.level_size())
    // Where the overview camera puts a spot, as shape_view.js projects it (+x to the right looking down -z).
    const spot = (p) => {
      const f = [cam.target[0] - cam.eye[0], cam.target[1] - cam.eye[1], cam.target[2] - cam.eye[2]], fl = Math.hypot(...f), fw = f.map((v) => v / fl)
      const rl = Math.hypot(fw[2], fw[0]), r = [-fw[2] / rl, 0, fw[0] / rl], u = [r[1] * fw[2] - r[2] * fw[1], r[2] * fw[0] - r[0] * fw[2], r[0] * fw[1] - r[1] * fw[0]]
      const d = [p[0] - cam.eye[0], p[1] - cam.eye[1], p[2] - cam.eye[2]], z = d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2], t = Math.tan(cam.fov * Math.PI / 360)
      return [Math.floor(W / 2 + (d[0] * r[0] + d[2] * r[2]) / (z * t * W / H) * (W / 2)), Math.floor(H / 2 - (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / (z * t) * (H / 2))]
    }
    const picture = (g) => {
      view.begin()
      built.game.draw(g.w)
      const rgba = new Uint8ClampedArray(W * H * 4)
      const painted = view.draw(rgba, W, H, cam)
      return { rgba, painted, at: ([x, y]) => rgba[(y * W + x) * 4 + 3] === 255 }
    }
    const first = picture(new_game(built.game, 1))
    check('shapes: the page meshes both with @keel-engine/shapes and paints them where the camera puts them', view.frame.length === 2 && view.meshes === 2 && first.painted > 200 && first.at(spot([5, 0.5, 5])) && first.at(spot([11, 0, 9])) && !first.at([2, 2]), JSON.stringify({ n: view.frame.length, painted: first.painted, tower: spot([5, 0.5, 5]), block: spot([11, 0, 9]) }))
    const t = JSON.parse(canon)
    t.things.find((x) => x.key === 'tower').at = [12, 3]
    const took = built.level_set(JSON.stringify(t))
    const next = picture(new_game(built.game, 1))
    check('shapes: a level_set move draws the tower at its new spot at the next fresh start, with no new mesh', took === '' && next.at(spot([12, 0.5, 3])) && !next.at(spot([5, 0.5, 5])) && view.meshes === 2, JSON.stringify({ took, meshes: view.meshes }))
  } catch (e) {
    check('shapes: the page\'s game and shape_view.js run in node', false, e.stack)
  }

  // --- The browser copy of @keel-engine/shapes is what its sources say. ---
  const fresh = spawnSync(process.execPath, [resolve(compiler, '../packages/shapes/tools/browser.mjs'), '--check'], { encoding: 'utf8' })
  check('shapes: packages/shapes/browser is what packages/shapes/src strips to', fresh.status === 0, fresh.stderr.slice(0, 400))
}
