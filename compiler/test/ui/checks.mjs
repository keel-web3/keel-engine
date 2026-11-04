// The UI layer (M17). run.mjs calls this with its check(); each part says what it proves. station.mol is the public
// example (a HUD, a pause menu, a dialog, a sign in the world, a monitor panel); widgets.mol holds every other widget.
// The layer's pixels come from ui_shot.cpp (C++) and ui_shot.mjs (TS), built beside each game's own files.
import { spawnSync } from 'node:child_process'
import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function ui({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'ui')
  mkdirSync(dir, { recursive: true })
  copyFileSync(join(compiler, 'examples/ui/station.mol'), join(dir, 'station.mol'))
  copyFileSync(join(compiler, 'examples/ui/station.replay.json'), join(dir, 'station.replay.json'))
  copyFileSync(join(here, 'ui/widgets.mol'), join(dir, 'widgets.mol'))
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: dir, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }

  // --- The language: it checks, it formats as written, and its mistakes say what they are. ---
  for (const game of ['station.mol', 'widgets.mol']) {
    check(`ui: ${game} checks`, json(run('check', game, '--json'))?.ok === true, run('check', game).stdout)
    check(`ui: ${game} formats as written`, run('fmt', game, '--check').status === 0, run('fmt', game).stdout.slice(0, 800))
  }
  const refused = (name, text, code) => {
    writeFileSync(join(dir, name), text)
    const got = json(run('check', name, '--json'))
    check(`ui: ${name} is refused with ${code}`, got?.ok === false && got.diagnostics.some((d) => d.code === code), JSON.stringify(got?.diagnostics))
  }
  const base = 'module bad\n\nstate game {\n  var n: i32 = 0\n\n  action go {\n    n = 1\n  }\n\n  rule tick {\n    n = n\n  }\n}\n\n'
  refused('bad_world.mol', base + 'screen S on world width 2 {\n  title "x"\n}\n', 'MOL0110')
  refused('bad_style.mol', base + 'theme {\n  glow = 3\n}\n', 'MOL0201')
  refused('bad_style_value.mol', base + 'theme {\n  accent = game.n\n}\n', 'MOL0301')
  refused('bad_themes.mol', base + 'theme {\n  pad = 4\n}\n\ntheme {\n  gap = 4\n}\n', 'MOL0202')
  refused('bad_input.mol', base + 'screen S on screen {\n  on jump = game.go()\n}\n', 'MOL0201')
  refused('bad_bar.mol', base + 'screen S on screen {\n  bar "x" = "full" of 10\n}\n', 'MOL0301')
  refused('bad_at.mol', base + 'screen S on world at 3 {\n  title "x"\n}\n', 'MOL0301')

  // --- The layer's pixels: C++ and TS paint the same bytes, at 720, 1440 and 2160 rows, with the panels. ---
  const shots = (game, sizes, inputs) => {
    const cpp = join(dir, `${game}-cpp`), web = join(dir, `${game}-web`)
    const a = run('build', '--target', 'cpp', `${game}.mol`, '-o', cpp, '--json')
    const b = run('build', '--target', 'browser', `${game}.mol`, '-o', web, '--json')
    copyFileSync(join(here, 'ui/ui_shot.cpp'), join(cpp, 'ui_shot.cpp'))
    const cc = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'ui_shot.cpp', '-o', 'shot'], { encoding: 'utf8', cwd: cpp })
    const args = [...sizes.flat().map(String), '--', ...inputs]
    const c = spawnSync(join(cpp, 'shot'), [join(dir, `${game}.cpp.rgba`), ...args], { encoding: 'utf8', cwd: cpp })
    const t = spawnSync(process.execPath, ['--no-warnings', join(here, 'ui/ui_shot.mjs'), web, join(dir, `${game}.ts.rgba`), ...args], { encoding: 'utf8' })
    const read = (f) => { try { return readFileSync(f) } catch { return Buffer.alloc(0) } }
    return { built: a.status === 0 && b.status === 0 && cc.status === 0, why: a.stdout + b.stdout + cc.stderr.slice(0, 1500) + c.stderr + t.stderr, cpp: read(join(dir, `${game}.cpp.rgba`)), ts: read(join(dir, `${game}.ts.rgba`)), cppText: c.stdout, tsText: t.stdout, web }
  }
  const sizes = [[1280, 720], [2560, 1440], [3840, 2160]]
  const station = shots('station', sizes, ['down'])
  check('ui: station builds as cpp and browser, and both drivers run', station.built && station.cpp.length > 0 && station.ts.length > 0, station.why)
  const total = sizes.reduce((n, [w, h]) => n + w * h * 4, 0)
  check('ui: C++ and TS paint the same layer bytes at 720, 1440 and 2160 rows, panels and all', station.cpp.length > total && station.cpp.equals(station.ts), `${station.cpp.length} vs ${station.ts.length}`)
  check('ui: and say the same elements and ScreenDoc', station.cppText !== '' && station.cppText === station.tsText)
  const [elements, docs] = (() => { try { return station.cppText.trim().split('\n').map((l) => JSON.parse(l)) } catch { return [[], []] } })()
  const el = (id) => elements.find((e) => e.id === id)
  check('ui: every element has a ui: id, its type, screen, layer and rect', elements.length > 10 && elements.every((e) => e.id.startsWith('ui:') && e.type && e.screen && ['screen', 'world', 'panel'].includes(e.on) && e.rect.length === 4), JSON.stringify(elements.slice(0, 3)))
  check('ui: the HUD bar and the dialog are on the screen layer, the sign on world and the monitor on a panel', el('ui:Hud.hud0.bar0')?.on === 'screen' && el('ui:Talk.captain')?.type === 'dialog' && el('ui:Sign')?.on === 'world' && el('ui:Monitor')?.on === 'panel', JSON.stringify([el('ui:Hud.hud0.bar0'), el('ui:Sign'), el('ui:Monitor')]))
  check('ui: a button says what it fires, with its arguments by name', el('ui:Talk.captain.button2')?.action === 'game.next' && JSON.stringify(el('ui:Talk.captain.button2')?.value) === '{}', JSON.stringify(el('ui:Talk.captain.button2')))
  check('ui: the ScreenDoc is keel-ui-screen@1, one a screen that shows (Pause waits for its when), with its layer', Array.isArray(docs) && docs.length === 4 && !docs.some((d) => d.screen === 'Pause') && docs.every((d) => d.schema === 'keel-ui-screen@1') && docs.find((d) => d.screen === 'Sign')?.layer === 'world', JSON.stringify(docs?.map?.((d) => [d.screen, d.layer])))

  // Crisp at any scale: a glyph's edge stays a pixel or so wide however big the text is drawn, so the share of its pixels that
  // lie between surface and ink falls as it grows (three times the rows, about a third the share). A picture scaled up would
  // blur its edges as wide as it grew, and the share would hold. Measured on the dialog's text.
  const edge = (buf, offset, W, rect, scale) => {
    const [x0, y0, w, h] = rect.map((v) => Math.round(v * scale))
    const lum = (x, y) => { const p = offset + (y * W + x) * 4; return buf[p] + buf[p + 1] + buf[p + 2] }
    const base = lum(x0 + 1, y0 + 1), ink = 3 * 232 - 60
    let inked = 0, partial = 0
    for (let y = y0; y < y0 + h; y += 1) {
      for (let x = x0; x < x0 + w; x += 1) {
        const l = lum(x, y)
        if (l >= ink) inked += 1
        else if (l > base + 60) partial += 1
      }
    }
    return { inked, partial, share: Math.round((partial / Math.max(1, inked)) * 100) / 100 }
  }
  let offset = 0
  const edges = sizes.map(([w, h]) => {
    // The rects are the last layout's, at 2160 rows.
    const got = edge(station.cpp, offset, w, el('ui:Talk.captain.text1')?.rect ?? [0, 0, 1, 1], h / 2160)
    offset += w * h * 4
    return got
  })
  check('ui: text is crisp at 720, 1440 and 2160 rows: its edge pixels fall as a share of its ink (under half at 2160 what it is at 720), and it has ink at each', edges.every((e) => e.inked > 50) && edges[1].share < edges[0].share && edges[2].share < edges[1].share && edges[2].share < edges[0].share * 0.5, JSON.stringify(edges))

  const widgets = shots('widgets', [[1280, 720]], ['right', 'down'])
  check('ui: widgets: C++ and TS paint the same bytes', widgets.built && widgets.cpp.length === 1280 * 720 * 4 && widgets.cpp.equals(widgets.ts) && widgets.cppText === widgets.tsText, widgets.why)
  const wel = (() => { try { return JSON.parse(widgets.cppText.split('\n')[0]) } catch { return [] } })()
  check('ui: widgets: right then down in a 3-column inventory lands on the fifth slot', wel.find((e) => e.focus)?.id === 'ui:Bag.slots.slot4' && wel.find((e) => e.focus)?.text === 'Coin', JSON.stringify(wel.find((e) => e.focus)))
  check('ui: widgets: a table row\'s id carries its key, and chat shows its last rows', wel.some((e) => e.id === 'ui:Log.items[3]' && e.type === 'row') && wel.filter((e) => e.type === 'line').length === 8, JSON.stringify(wel.filter((e) => e.type === 'row').map((e) => e.id)))

  // --- Navigation driven by a replay: `ui` lines route through the layer, and the game sees only the actions they fire. ---
  const replay = (file, ...engine) => json(run('replay', file, ...engine, '--json'))
  const snap = (file) => json(run('snapshot', '--replay', file, '--frame', '120', '--json'))
  const viaUi = [replay('station.replay.json'), replay('station.replay.json', '--engine', 'ts')]
  check('ui: the navigation replay plays on C++ and TS to one digest', viaUi[0]?.ok === true && viaUi[1]?.ok === true && viaUi[0].digest === viaUi[1].digest, JSON.stringify(viaUi))
  const cols = snap('station.replay.json')?.tables?.[0]?.columns
  check('ui: it read the dialog, hushed it, paused, turned the volume up twice and resumed', cols?.talk?.[0] === 0 && cols?.volume?.[0] === 7 && cols?.paused?.[0] === false, JSON.stringify(cols))
  // The same game played by its actions alone, with no `ui` line: the digest is the same.
  const actions = { schema: 'molten-replay@1', entry: 'station.mol', seed: 1, frames: 120, inputs: [
    { frame: 6, action: 'game.next', value: {} }, { frame: 8, action: 'game.hush', value: {} }, { frame: 20, action: 'game.pause', value: {} },
    { frame: 31, action: 'game.louder', value: { by: 1 } }, { frame: 32, action: 'game.louder', value: { by: 1 } }, { frame: 41, action: 'game.resume', value: {} }] }
  writeFileSync(join(dir, 'actions.replay.json'), JSON.stringify(actions))
  check('ui: the same play as plain actions gives the same digest', replay('actions.replay.json')?.digest === viaUi[0]?.digest, JSON.stringify(replay('actions.replay.json')))
  // And the same game with no UI layer at all (no theme, no screens), played by those actions: the same digest again.
  const bare = readFileSync(join(dir, 'station.mol'), 'utf8').replace(/\ntheme \{[\s\S]*?\n\}\n/, '\n').replace(/\nscreen [\s\S]*$/, '\n')
  writeFileSync(join(dir, 'bare.mol'), bare)
  writeFileSync(join(dir, 'bare.replay.json'), JSON.stringify({ ...actions, entry: 'bare.mol' }))
  const without = [replay('bare.replay.json'), replay('bare.replay.json', '--engine', 'ts')]
  check('ui: without the layer, the game plays to the same digest, C++ and TS', !/screen |theme/.test(bare) && without.every((r) => r?.ok === true && r.digest === viaUi[0]?.digest), JSON.stringify(without))
  // A `ui` line in a game with no layer names nothing this build has.
  writeFileSync(join(dir, 'bare_ui.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'bare.mol', seed: 1, frames: 10, inputs: [{ frame: 2, ui: 'confirm' }] }))
  const stray = replay('bare_ui.replay.json')
  check('ui: a `ui` line in a game off the layer is an unknown input, as any other', stray?.ok === false || JSON.stringify(stray).includes('names nothing'), JSON.stringify(stray))

  // --- The page and the support grid. ---
  const page = (() => { try { return readFileSync(join(station.web, 'index.html'), 'utf8') } catch { return '' } })()
  check('ui: the browser page paints the layer on its own canvas and routes keys to it', page.includes("import { ui as layer_ui } from './molten.js'") && page.includes('layer.paint(g)') && page.includes('...layer.take()'))
  writeFileSync(join(dir, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'station', entry: 'station.mol', prefix: 'station', targets: ['steam-mac', 'browser', 'gbc', 'n64'] }))
  const grid = json(run('support', 'station.mol', '--json'))
  const form = (id) => grid?.pipelines?.find((p) => p.id === id)?.ui?.form
  check('ui: support says each class\'s nearest form: vector on desktop and browser, a tile font on tiles-8, a bitmap font on early-3d', form('steam-mac') === 'vector' && form('browser') === 'vector' && form('gbc') === 'tile-font' && form('n64') === 'bitmap-font', JSON.stringify(grid?.pipelines?.map((p) => [p.id, p.ui?.form])))
}
