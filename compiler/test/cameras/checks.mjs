// M16: cameras. run.mjs calls this with its check(); each part says what it proves. The example is examples/cameras.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'

export default async function cameras({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'cameras')
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const example = join(compiler, 'examples/cameras/cameras.mol')
  const source = readFileSync(example, 'utf8')
  const game = (name, text) => {
    const dir = join(root, name)
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'cameras.mol'), text)
    return join(dir, 'cameras.mol')
  }
  const digest = (entry, ticks, target) => {
    const file = join(root, `${target}-${ticks}-${Math.random().toString(36).slice(2)}.replay.json`)
    writeFileSync(file, JSON.stringify({ schema: 'molten-replay@1', entry, seed: 1, frames: ticks, inputs: [] }))
    const r = json(run('replay', file, '--json', ...(target ? ['--engine', target] : [])))
    return r?.digest ?? null
  }

  // --- The example checks, fmt keeps it, and the language parts each do what they say. ---
  const checked = run('check', example, '--json')
  check('cameras: the example checks clean', checked.status === 0, checked.stdout + checked.stderr)
  const fmt = run('fmt', example, '--check')
  check('cameras: fmt keeps every camera line on one line, as written', fmt.status === 0, fmt.stdout + fmt.stderr)

  // --- C++ and TS: the same camera bits at every tick (eye, look, up, fov, size and the view matrix, live and each). ---
  const cpp = join(root, 'cpp'), ts = join(root, 'ts')
  const builtCpp = run('build', '--target', 'cpp', '--play', example, '-o', cpp, '--json')
  const builtTs = run('build', '--target', 'ts', example, '-o', ts, '--json')
  check('cameras: the play build has the rig, its link and cameras.json', builtCpp.status === 0 && existsSync(join(cpp, 'molten_camera.hpp')) && existsSync(join(cpp, 'molten_camera_link.hpp')) && existsSync(join(cpp, 'cameras.json')), builtCpp.stdout + builtCpp.stderr)
  check('cameras: the TS build has them in game.ts', builtTs.status === 0 && readFileSync(join(ts, 'game.ts'), 'utf8').includes('export const cameras'), builtTs.stdout + builtTs.stderr)
  const rig = readFileSync(join(cpp, 'molten_camera.hpp'), 'utf8')
  check('cameras: only the kinds the game uses are in its build', ['follow', 'orbit', 'side_scroller'].every((k) => rig.includes(`// ${k}:`)) && !['first_person', 'iso', 'rts', 'cinematic', 'rail', 'top_down', 'third_person'].some((k) => rig.includes(`// ${k}:`)), rig.match(/\/\/ [a-z_]+:/g)?.join(' '))
  const list = (() => { try { return JSON.parse(readFileSync(join(cpp, 'cameras.json'), 'utf8')) } catch { return null } })()
  check('cameras: cameras.json lists each camera, its kind, target and params', list?.schema === 'molten-cameras@1' && list.cameras?.map((c) => `${c.id}:${c.kind}:${c.target}`).join(' ') === 'camera:chase:follow:Runner#1 camera:spin:orbit:Runner#2 camera:side:side_scroller:Runner#1' && list.cameras[0].params.lag === 6 && list.cameras[1].transition?.blend === 60, JSON.stringify(list)?.slice(0, 600))
  copyFileSync(join(here, 'cameras/bits_host.cpp'), join(cpp, 'bits_host.cpp'))
  const host = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'bits_host.cpp', '-o', 'bits'], { encoding: 'utf8', cwd: cpp })
  check('cameras: the bits host compiles', host.status === 0, host.stderr.slice(0, 800))
  const cbits = spawnSync(join(cpp, 'bits'), ['600'], { encoding: 'utf8', cwd: cpp, maxBuffer: 1 << 26 }).stdout
  const tbits = spawnSync(process.execPath, ['--no-use-std-math-pow', join(here, 'cameras/bits.mjs'), ts, '600'], { encoding: 'utf8', maxBuffer: 1 << 26 }).stdout
  const lines = cbits.split('\n').filter(Boolean)
  const firstOff = lines.findIndex((l, i) => l !== tbits.split('\n')[i])
  check('cameras: C++ and TS give the same camera bits at every tick, 0 to 600', lines.length === 601 && cbits === tbits, `first differs at ${firstOff}: ${lines[firstOff]} / ${tbits.split('\n')[firstOff]}`)
  check('cameras: the cameras move (not the same bits each tick)', new Set(lines.map((l) => l.split(' ').slice(1).join(' '))).size > 500, lines.slice(0, 3).join('\n'))

  // --- The link's view of the rig: chase live, then spin blending in from tick 200, then side from 400. ---
  const linkHost = join(cpp, 'cams_host.cpp')
  writeFileSync(linkHost, '#define main molten_run_main\n#include "game.cpp"\n#undef main\nint main() { using namespace molten_game; static Game g; the_game = &g; new_game(g, 1);\n  for (int t = 1; t <= 430; t += 1) { one_frame(g, {}); if (t == 100 || t == 230 || t == 430) std::printf("%s\\n", keel_cams()); }\n  return 0; }\n')
  const lh = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'cams_host.cpp', '-o', 'cams'], { encoding: 'utf8', cwd: cpp })
  const said = lh.status === 0 ? spawnSync(join(cpp, 'cams'), [], { encoding: 'utf8', cwd: cpp }).stdout.trim().split('\n').map((l) => { try { return JSON.parse(l) } catch { return null } }) : []
  check('cameras: chase is live at tick 100', said[0]?.live === 'chase' && said[0].blend === null, JSON.stringify(said[0])?.slice(0, 300))
  check('cameras: spin blends in from chase at tick 200 over 60 ticks', said[1]?.live === 'spin' && said[1].blend?.from === 'chase' && said[1].blend.at === 200 && said[1].blend.ticks === 60, JSON.stringify(said[1])?.slice(0, 300))
  check('cameras: side is live at tick 430, a cut', said[2]?.live === 'side' && said[2].blend === null && said[2].cameras.find((c) => c.name === 'side')?.live === true, JSON.stringify(said[2])?.slice(0, 300))

  // --- The replay: the same digest with or without the cameras, in C++ and TS; a `read` camera changes it in both. ---
  const without = game('without', source.replace(/^cameras .*\n/m, '').replace(/^camera .*\n/gm, ''))
  const withRead = game('read', source.replace('camera chase follow on Runner[1]', 'camera chase follow on Runner[1] read'))
  const base = digest(example, 600)
  check('cameras: the replay digest is the same with or without the camera lines', base !== null && digest(without, 600) === base, `${base} / ${digest(without, 600)}`)
  check('cameras: and the TS replay gives it too', digest(example, 600, 'ts') === base, `${digest(example, 600, 'ts')} / ${base}`)
  const read = digest(withRead, 600)
  check('cameras: a camera the game reads (`read`) is in the digest, the same in C++ and TS', read !== null && read !== base && digest(withRead, 600, 'ts') === read, `${read} / ${digest(withRead, 600, 'ts')}`)
  const fmtRead = run('fmt', withRead, '--check')
  check('cameras: fmt keeps `read`', fmtRead.status === 0, fmtRead.stdout + fmtRead.stderr)

  // --- Stage 2: the per-game list in molten.json, `molten assets` and the triggers palette. ---
  const assets = json(run('assets', example, '--json'))
  const cams = assets?.assets?.filter((x) => x.kind === 'camera') ?? []
  check('cameras: molten assets lists each camera as camera:NAME, with its entry and no thumbnail', cams.map((x) => x.id).join(' ') === 'camera:chase camera:spin camera:side' && cams[0].thumbnail === null && cams[0].camera?.kind === 'follow' && cams[0].span.endsWith('cameras.mol:45'), JSON.stringify(cams).slice(0, 500))
  const palette = json(run('triggers', example, '--json'))
  check('cameras: the triggers palette lists the cameras and their whens', palette?.cameras?.map((c) => `${c.name}:${c.when}`).join(' ') === 'chase:null spin:play.mode == look side:play.mode == side', JSON.stringify(palette?.cameras)?.slice(0, 400))
  const plain = json(run('triggers', without, '--json'))
  check('cameras: a game with none has no cameras in its palette', plain !== null && !('cameras' in plain), JSON.stringify(plain)?.slice(0, 200))
  {
    const dir = join(root, 'project')
    mkdirSync(dir, { recursive: true })
    writeFileSync(join(dir, 'cameras.mol'), source.replace(/^cameras .*\n/m, ''))
    writeFileSync(join(dir, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'cams', title: 'Cams', entry: 'cameras.mol' }, null, 2) + '\n')
    const before = readFileSync(join(dir, 'molten.json'), 'utf8')
    const unlisted = json(run('check', join(dir, 'cameras.mol'), '--json'))
    check('cameras: with no list anywhere, every camera is MOL0901', unlisted?.diagnostics?.filter((d) => d.code === 'MOL0901').length === 3, JSON.stringify(unlisted)?.slice(0, 400))
    const set = json(run('project', 'set', dir, 'cameras', 'follow,orbit,side_scroller', '--json'))
    check('cameras: molten project set cameras writes the list', set?.ok === true && JSON.stringify(JSON.parse(readFileSync(join(dir, 'molten.json'), 'utf8')).cameras) === '["follow","orbit","side_scroller"]', JSON.stringify(set))
    check('cameras: and the game checks clean against it', run('check', join(dir, 'cameras.mol'), '--json').status === 0)
    const narrow = json(run('project', 'set', dir, 'cameras', 'follow,side_scroller', '--json'))
    const spun = json(run('check', join(dir, 'cameras.mol'), '--json'))
    check('cameras: a list without orbit makes spin a MOL0901 at its line', narrow?.ok === false || (spun?.diagnostics?.length === 1 && spun.diagnostics[0].code === 'MOL0901' && spun.diagnostics[0].span.line === 46), JSON.stringify([narrow, spun]).slice(0, 600))
    const bad = json(run('project', 'set', dir, 'cameras', 'follow,dolly', '--json'))
    check('cameras: project set refuses a kind that isn\'t one', bad?.ok === false && bad.diagnostics?.[0]?.code === 'MOL0730', JSON.stringify(bad))
    const kept = readFileSync(join(dir, 'molten.json'), 'utf8')
    const refused = json(run('project', 'unset', dir, 'cameras', '--json'))
    check('cameras: unset is refused while the game has cameras, untouched', refused?.ok === false && refused.diagnostics?.[0]?.code === 'MOL0901' && readFileSync(join(dir, 'molten.json'), 'utf8') === kept, JSON.stringify(refused)?.slice(0, 300))
    writeFileSync(join(dir, 'cameras.mol'), source.replace(/^cameras .*\n/m, '').replace(/^camera .*\n/gm, ''))
    const unset = json(run('project', 'unset', dir, 'cameras', '--json'))
    check('cameras: and with none, unset gives back the bytes', unset?.ok === true && readFileSync(join(dir, 'molten.json'), 'utf8') === before, JSON.stringify(unset))
  }

  // --- Stage 3: what each machine draws of each camera, in `molten support` and views.json. ---
  const gbc = json(run('support', example, '--target', 'gbc', '--json'))?.pipelines?.[0]?.cameras
  check('cameras: on tiles-8 a camera is a scroll: follow and side_scroller exact, orbit the nearest, follow, with why', gbc?.map((c) => `${c.name}:${c.as}:${c.draws}:${c.outcome}`).join(' ') === 'chase:follow:scroll:exact spin:follow:scroll:nearest side:side_scroller:scroll:exact' && gbc[1].why?.length > 10, JSON.stringify(gbc))
  const n64 = json(run('support', example, '--target', 'n64', '--json'))?.pipelines?.[0]?.cameras
  check('cameras: on early-3d every kind is a view matrix, exact', n64?.length === 3 && n64.every((c) => c.draws === 'view' && c.outcome === 'exact' && c.as === c.kind), JSON.stringify(n64))
  const plainSupport = json(run('support', without, '--target', 'gbc', '--json'))
  check('cameras: a game with none has no cameras in support', plainSupport?.pipelines?.length === 1 && !('cameras' in plainSupport.pipelines[0]), JSON.stringify(plainSupport?.pipelines?.[0])?.slice(0, 200))
  const views = (() => { try { return JSON.parse(readFileSync(join(cpp, 'views.json'), 'utf8')) } catch { return null } })()
  check('cameras: views.json gives each view its cameras', views?.views?.length > 0 && views.views.every((v) => v.view.cameras?.length === 3), JSON.stringify(views?.views?.map((v) => [v.names, v.view.cameras]))?.slice(0, 500))

  // --- Stage 4: the link lines in the stand-in host, through the desktop host's own editor_cameras.hpp. ---
  copyFileSync(join(here, 'cameras/cam_host.cpp'), join(cpp, 'cam_host.cpp'))
  const desk = join(compiler, '../native/platform/desktop/src')
  const ch = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'cam_host.cpp', '-o', 'cam_host'], { encoding: 'utf8', cwd: cpp })
  check('cameras: the link stand-in compiles with the host\'s editor_cameras.hpp', ch.status === 0, ch.stderr.slice(0, 800))
  const linkLines = ['g 100', 'cams', 'cam use spin', 'cam set chase lag 4', 'cam set chase lag', 'cam set chase spin 3', 'cam set nope lag 1', 'cam use camera:chase', 'cam blend chase spin 10',
    'f', 'f', 'f', 'f', 'f', 'f', 'f', 'f', 'f', 'f', 'f', 'cam use game', 'objects', 'cam blend chase spin 0', 'cam use dolly', 'edit on', 'cams', 'cam use chase', 'cam use game', 'cam use editor', 'edit off', 'cams']
  const talk = () => spawnSync(join(cpp, 'cam_host'), [], { encoding: 'utf8', cwd: cpp, input: linkLines.join('\n') + '\n' }).stdout
  const linkSaid = talk()
  writeFileSync(join(root, 'link.txt'), linkSaid)
  const out = linkSaid.trim().split('\n')
  const at = (prefix, from = 0) => out.findIndex((l, i) => i >= from && l.startsWith(prefix))
  const obj = (l) => { try { return JSON.parse(l.slice(l.indexOf('{'))) } catch { return null } }
  const cams0 = obj(out[at('cams ')])
  check('cameras: `cams` lists each camera, which is live and what the view uses, in a frame', cams0?.frame === 1 && cams0.using === 'game' && cams0.editing === false && cams0.live === 'chase' && cams0.tick === 100 && cams0.count === 3 && cams0.cameras.map((c) => `${c.name}:${c.kind}:${c.live}`).join(' ') === 'chase:follow:true spin:orbit:false side:side_scroller:false', out[at('cams ')])
  const use = obj(out[at('cam {')])
  const seen = out[at('cam {') + 1]?.split(' ').slice(2, 5).map(Number)
  check('cameras: `cam use spin` previews through spin at the tick the game is at, the next frame drawn from its eye', use?.using === 'spin' && use.camera?.id === 'spin' && seen?.length === 3 && seen.every((v, k) => Math.abs(v - use.camera.eye[k]) < 1e-3 * Math.max(1, Math.abs(v))), `${out[at('cam {')]}\n${out[at('cam {') + 1]}`)
  check('cameras: `cam set` tunes a param live, and puts the source\'s back', out.includes('Tuned camera chase lag to 4: live, from this frame') && out.includes('Tuned camera chase lag back to the source\'s 6: live, from this frame'), out.filter((l) => l.startsWith('Tuned') || l.startsWith('Refused')).join('\n'))
  check('cameras: `cam set` refuses a param the kind has not, and a camera there isn\'t', out.some((l) => l.startsWith('Refused cam set chase spin 3: camera chase has no spin')) && out.some((l) => l.startsWith('Refused cam set nope lag 1: no camera called nope')), out.filter((l) => l.startsWith('Refused')).join('\n'))
  const bl = at('cam {"frame"', at('Tuned camera chase lag back'))
  const chaseUse = obj(out[bl]), blend = obj(out[bl + 2])
  const blendViews = out.slice(bl + 3).filter((l) => l.startsWith('view ')).slice(0, 12).map((l) => l.split(' ').slice(2, 5).map(Number))
  check('cameras: `cam blend chase spin 10` previews a blend from chase to spin over 10 frames', blend?.using === 'blend' && blend.blend?.from === 'chase' && blend.blend.to === 'spin' && blend.blend.frames === 10 && chaseUse?.using === 'chase', `${out[bl]}\n${out[bl + 2]}`)
  const near = (a, b) => a.every((v, k) => Math.abs(v - b[k]) < 1e-3 * Math.max(1, Math.abs(v)))
  check('cameras: the blend starts on chase\'s eye, moves, and ends on spin\'s', blendViews.length === 12 && near(blendViews[0], blend.camera.eye) && near(blendViews[10], use.camera.eye) && !near(blendViews[5], blendViews[0]) && near(blendViews[11], blendViews[10]), JSON.stringify(blendViews))
  check('cameras: a blend preview is the same each time (the same lines, the same views)', talk() === linkSaid)
  const objects = obj(out[at('objects ')])
  const camObjs = objects?.objects?.filter((o) => o.what === 'camera') ?? []
  check('cameras: `objects` lists the cameras with their eye as pos, what they look at and their target', camObjs.map((o) => o.id).join(' ') === 'camera:chase camera:spin camera:side' && camObjs[0].target === 'Runner#1' && camObjs[0].pos?.length === 3 && camObjs[0].look?.length === 3 && objects.count === objects.objects.length && camObjs[0].values?.lag?.origin === 'source', out[at('objects ')]?.slice(0, 600))
  check('cameras: a blend of 0 frames and a camera there isn\'t are refused, each in a line', out.some((l) => l.startsWith('Refused cam blend chase spin 0: cam blend takes two cameras')) && out.some((l) => l.startsWith('Refused cam use dolly: no camera called dolly')), out.filter((l) => l.startsWith('Refused cam')).join('\n'))
  const ed = at('edit {"on": true')
  const editCams = obj(out[at('cams ', ed)])
  check('cameras: edit mode starts on the editor camera, kept apart', editCams?.using === 'editor' && editCams.editing === true && out[at('cams ', ed) + 1] === 'view editor', out.slice(ed, ed + 3).join('\n'))
  const edUse = at('cam {', ed)
  check('cameras: in edit mode `cam use chase` previews through chase, `cam use editor` goes back', obj(out[edUse])?.using === 'chase' && out[edUse + 1].startsWith('view game ') && out.some((l, i) => i > edUse && l.startsWith('cam {') && obj(l)?.using === 'editor' && out[i + 1] === 'view editor'), out.slice(edUse, edUse + 8).join('\n'))
  check('cameras: `cam use game` works in edit mode', out.some((l, i) => i > edUse && l.startsWith('cam {') && obj(l)?.using === 'game' && out[i + 1]?.startsWith('view game ')), out.slice(edUse, edUse + 8).join('\n'))
  const after = obj(out[at('cams ', at('edit {"on": false'))])
  check('cameras: out of edit mode, Play keeps the game\'s live camera', after?.using === 'game' && after.editing === false, JSON.stringify(after)?.slice(0, 200))
  {
    const noCam = join(root, 'none-host')
    run('build', '--target', 'cpp', '--play', without, '-o', noCam, '--json')
    copyFileSync(join(here, 'cameras/cam_host.cpp'), join(noCam, 'cam_host.cpp'))
    writeFileSync(join(noCam, 'weak.cpp'), '#include <cstring>\nextern "C" int keel_cam_count() { return 0; }\nextern "C" const char* keel_cams() { return "{\\"tick\\": 0, \\"live\\": null, \\"blend\\": null, \\"count\\": 0, \\"cameras\\": []}"; }\nextern "C" int keel_cam_frame(const char*, double*, const char** s) { *s = "no cameras"; return 0; }\nextern "C" void keel_cam_mix(const double*, const double*, double, const char*, double*) {}\nextern "C" int keel_cam_set(const char*, const char*, const char*, const char** s) { *s = "Refused cam set: this build has no cameras"; return 0; }\nextern "C" const char* keel_cam_objects() { return ""; }\n')
    const nb = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'cam_host.cpp', 'weak.cpp', '-o', 'cam_host'], { encoding: 'utf8', cwd: noCam })
    const none = nb.status === 0 ? spawnSync(join(noCam, 'cam_host'), [], { encoding: 'utf8', cwd: noCam, input: 'cams\ncam use chase\ncam use editor\ncam use game\n' }).stdout.trim().split('\n') : [nb.stderr.slice(0, 400)]
    check('cameras: a game with none can still choose editor and app views', obj(none[0])?.count === 0 && none[2]?.startsWith('Refused cam use chase: this game declares no cameras') && obj(none[4])?.using === 'editor' && none[5] === 'view editor' && obj(none[6])?.using === 'game' && none[7] === 'view app', none.join('\n'))
  }

  // --- Shipping builds: no camera files, and a game with none gets none of it. ---
  const ship = join(root, 'ship')
  const shipped = run('build', '--target', 'cpp', example, '-o', ship, '--json')
  check('cameras: a shipping build (modules, no run layer) has no camera file', shipped.status === 0 && existsSync(join(ship, 'cameras.hpp')) && !readdirSync(ship).some((f) => f.startsWith('molten_camera') || f === 'cameras.json'), (shipped.stdout + shipped.stderr).slice(0, 400))
  const none = join(root, 'none')
  run('build', '--target', 'cpp', '--play', without, '-o', none, '--json')
  check('cameras: a game with no camera line has no camera file and no camera word in its build', existsSync(join(none, 'game.cpp')) && !readdirSync(none).some((f) => f.startsWith('molten_camera') || f === 'cameras.json') && !readFileSync(join(none, 'molten_world.hpp'), 'utf8').includes('molten_camera') && !readFileSync(join(none, 'game.cpp'), 'utf8').includes('molten_camera'), readdirSync(none).join(' '))
}
