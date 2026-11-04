// M16: cameras. run.mjs calls this with its check(); each part says what it proves. The example is examples/cameras.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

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

  // --- Shipping builds: no camera files, and a game with none gets none of it. ---
  const ship = join(root, 'ship')
  const shipped = run('build', '--target', 'cpp', example, '-o', ship, '--json')
  check('cameras: a shipping build (modules, no run layer) has no camera file', shipped.status === 0 && existsSync(join(ship, 'cameras.hpp')) && !readdirSync(ship).some((f) => f.startsWith('molten_camera') || f === 'cameras.json'), (shipped.stdout + shipped.stderr).slice(0, 400))
  const none = join(root, 'none')
  run('build', '--target', 'cpp', '--play', without, '-o', none, '--json')
  check('cameras: a game with no camera line has no camera file and no camera word in its build', existsSync(join(none, 'game.cpp')) && !readdirSync(none).some((f) => f.startsWith('molten_camera') || f === 'cameras.json') && !readFileSync(join(none, 'molten_world.hpp'), 'utf8').includes('molten_camera') && !readFileSync(join(none, 'game.cpp'), 'utf8').includes('molten_camera'), readdirSync(none).join(' '))
}
