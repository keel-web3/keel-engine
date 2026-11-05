// The UI kit (M18). run.mjs calls this with its check(); each part says what it proves. examples/kit's hangar is the public
// example: a theme with `kit = scifi  seed = 7`, drawn from the kit by both runtimes. The pixels come from M17's ui_shot.cpp
// (C++) and ui_shot.mjs (TS); the recipe's JSON from molten (ui_kit.hpp) and from packages/ui (kit.ts, through kit_twin.mjs).
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function kit({ bin, scratch, check, compiler, here }) {
  const dir = join(scratch, 'kit')
  const kits = join(dir, 'kits')
  rmSync(dir, { recursive: true, force: true })
  mkdirSync(dir, { recursive: true })
  const hangar = readFileSync(join(compiler, 'examples/kit/hangar.mol'), 'utf8')
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_KITS_DIR: kits }
  const run = (cwd, ...a) => spawnSync(bin, a, { encoding: 'utf8', cwd, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  // A copy of the hangar in its own folder, its theme's kit and seed swapped.
  const game = (name, family = 'scifi', seed = 7, more = '') => {
    const at = join(dir, name)
    mkdirSync(at, { recursive: true })
    writeFileSync(join(at, 'hangar.mol'), hangar.replace('kit = scifi', `kit = ${family}`).replace('seed = 7', `seed = ${seed}`).replace('  radius = 10\n', `  radius = 10\n${more}`))
    return at
  }

  // --- The language and the recipe's pinned art. ---
  const main = game('main')
  check('kit: hangar.mol checks', json(run(main, 'check', 'hangar.mol', '--json'))?.ok === true, run(main, 'check', 'hangar.mol').stdout)
  check('kit: hangar.mol formats as written', run(main, 'fmt', 'hangar.mol', '--check').status === 0, run(main, 'fmt', 'hangar.mol').stdout.slice(0, 800))
  const pinned = spawnSync(process.execPath, [join(compiler, 'tools/ui_kit.mjs'), '--check'], { encoding: 'utf8' })
  check('kit: ui_kit.hpp\'s pinned icon and cursor masks are packages/ui\'s, and ui_kit.inc is ui_kit.hpp', pinned.status === 0, pinned.stderr + pinned.stdout)

  // --- One recipe, two languages: molten's kit JSON is packages/ui's, byte for byte, across families, seeds and themes. ---
  const themes = [
    ['', null],
    ['  border = 3\n  outline = 2\n  shadow = 4\n', { 12: 3, 16: 2, 17: 4 }],
    ['  surface = 0xf4efe6\n  raised = 0xffffff\n  ink = 0x1d2433\n', { 0: 0x1d2433, 2: 0xf4efe6, 3: 0xffffff }],
  ]
  const cases = [], made = []
  for (const family of ['clean', 'scifi', 'fantasy', 'pixel']) {
    for (const seed of [0, 7, 4294967295]) {
      for (const [t, [more, over]] of themes.entries()) {
        if (seed === 4294967295 && t > 0) continue
        const at = game(`twin-${family}-${seed}-${t}`, family, seed, more)
        const theme = [0xe8eef6, 0x93a1b5, 0x161d2a, 0x25324a, 0x5fd7ff, 0x6fdc8c, 0xff6b6b, 0x3a4a66, 0xa0000000, 8, 12, 10, 2, 22, 34, 16, 0, 0]
        for (const [k, v] of Object.entries(over ?? {})) theme[Number(k)] = v
        cases.push({ family, seed, version: 1, theme })
        made.push(json(run(at, 'ui', 'kit', 'hangar.mol', '--json')))
      }
    }
  }
  const twin = spawnSync(process.execPath, ['--no-warnings', join(here, 'ui/kit_twin.mjs'), JSON.stringify(cases)], { encoding: 'utf8' })
  const ts = twin.stdout.trim().split('\n')
  const cpp = made.map((m) => (m ? JSON.stringify(m.kit) : ''))
  const same = cpp.filter((c, i) => c !== '' && c === ts[i]).length
  check(`kit: molten and packages/ui make the same kit JSON for ${cases.length} kits (4 families, 3 seeds, 3 themes)`, twin.status === 0 && same === cases.length, `${same} of ${cases.length} ${twin.stderr.slice(0, 300)} ${cpp.find((c, i) => c !== ts[i])?.slice(0, 300)} vs ${ts.find((c, i) => c !== cpp[i])?.slice(0, 300)}`)
  const digests = new Set(made.map((m) => m?.digest))
  check('kit: each family, seed and theme is its own kit (no two digests the same)', digests.size === cases.length, `${digests.size} of ${cases.length}`)
  const k = made.find((m, i) => cases[i].family === 'scifi' && cases[i].seed === 0 && m?.kit?.theme?.[12] === 2 && m.kit.theme[2] === 0x161d2a)?.kit
  check('kit: the kit is keel-ui-kit@1 with its recipe, version, family, seed, key, theme, frame and pieces', k?.schema === 'keel-ui-kit@1' && k.recipe === 'keel/ui:kit' && k.version === 1 && k.family === 'scifi' && k.seed === 0 && /^[0-9a-f]{16}$/.test(k.key) && k.theme.length === 18 && k.frame?.corner && Array.isArray(k.pieces), JSON.stringify(k)?.slice(0, 400))
  const kinds = (kit) => ['frame', 'divider', 'icon', 'cursor'].map((x) => kit?.pieces?.filter((p) => p.kind === x).length)
  check('kit: 13 frame pieces, a divider, 10 icons and 2 cursors', JSON.stringify(kinds(k)) === '[13,1,10,2]', JSON.stringify(kinds(k)))

  // --- `molten ui kit`: every piece with its digest and preview PNG, cached by the kit's key. ---
  rmSync(kits, { recursive: true, force: true })
  const first = json(run(main, 'ui', 'kit', 'hangar.mol', '--json'))
  const second = json(run(main, 'ui', 'kit', 'hangar.mol', '--json'))
  check('kit: ui kit says molten-ui-kit@1, its pieces each with a digest and a preview PNG on disk', first?.schema === 'molten-ui-kit@1' && first.pieces.length === 26 && first.pieces.every((p) => /^[0-9a-f]{16}$/.test(p.digest) && existsSync(p.preview) && readFileSync(p.preview).subarray(1, 4).toString() === 'PNG') && existsSync(first.sheet), JSON.stringify(first)?.slice(0, 400))
  check('kit: the first run makes it, the second is a cache hit with the same pieces and digests', first?.cache === 'made' && second?.cache === 'hit' && JSON.stringify(first.pieces) === JSON.stringify(second.pieces) && first.digest === second.digest, `${first?.cache} then ${second?.cache}`)
  check('kit: the cache is by the kit\'s key', first?.dir === join(kits, first?.key ?? '') && readdirSync(kits).includes(first?.key), first?.dir)
  // A piece drawn again is the same bytes: the preview's digest doesn't depend on the run.
  rmSync(kits, { recursive: true, force: true })
  const third = json(run(main, 'ui', 'kit', 'hangar.mol', '--json'))
  check('kit: drawn again from nothing, every piece has the same digest', third?.cache === 'made' && JSON.stringify(third.pieces.map((p) => p.digest)) === JSON.stringify(first?.pieces?.map((p) => p.digest)))
  const other = json(run(main, 'ui', 'kit', 'hangar.mol', '--seed', '8', '--json'))
  check('kit: ui kit --seed 8 is another kit with its own key', other?.seed === 8 && other.key !== first?.key && other.digest !== first?.digest && other.cache === 'made', JSON.stringify(other)?.slice(0, 200))
  const bad = json(run(main, 'ui', 'kit', 'hangar.mol', '--family', 'wood', '--json'))
  check('kit: ui kit --family wood is refused with MOL1201', JSON.stringify(bad).includes('MOL1201'), JSON.stringify(bad))
  const wrapped = run(main, 'ui', 'kit', 'hangar.mol', '--version', '4294967297', '--json')
  check('kit: an oversized CLI version is refused before narrowing', wrapped.status !== 0 && json(wrapped)?.diagnostics?.some((d) => d.code === 'MOL1201'), wrapped.stdout)
  const future = json(run(main, 'ui', 'kit', 'hangar.mol', '--version', '9', '--json'))
  check('kit: ui kit --version 9 is refused with MOL0807', JSON.stringify(future).includes('MOL0807'), JSON.stringify(future))

  // --- The layer draws from the kit: C++ and TS paint the same bytes at 720, 1440 and 2160 rows. ---
  const shots = (at, name, sizes, inputs) => {
    const cppDir = join(dir, `${name}-cpp`), web = join(dir, `${name}-web`)
    const a = run(at, 'build', '--target', 'cpp', 'hangar.mol', '-o', cppDir, '--json')
    const b = run(at, 'build', '--target', 'browser', 'hangar.mol', '-o', web, '--json')
    copyFileSync(join(here, 'ui/ui_shot.cpp'), join(cppDir, 'ui_shot.cpp'))
    const cc = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', 'ui_shot.cpp', '-o', 'shot'], { encoding: 'utf8', cwd: cppDir })
    const args = [...sizes.flat().map(String), '--', ...inputs]
    const c = spawnSync(join(cppDir, 'shot'), [join(dir, `${name}.cpp.rgba`), ...args], { encoding: 'utf8', cwd: cppDir })
    const t = spawnSync(process.execPath, ['--no-warnings', join(here, 'ui/ui_shot.mjs'), web, join(dir, `${name}.ts.rgba`), ...args], { encoding: 'utf8' })
    const read = (f) => { try { return readFileSync(f) } catch { return Buffer.alloc(0) } }
    return { built: a.status === 0 && b.status === 0 && cc.status === 0, why: a.stdout + b.stdout + cc.stderr.slice(0, 1500) + c.stderr + t.stderr, cpp: read(join(dir, `${name}.cpp.rgba`)), ts: read(join(dir, `${name}.ts.rgba`)), cppText: c.stdout, tsText: t.stdout, cppDir, web }
  }
  const sizes = [[1280, 720], [2560, 1440], [3840, 2160]]
  const total = sizes.reduce((n, [w, h]) => n + w * h * 4, 0)
  const seven = shots(main, 'seven', sizes, ['down'])
  check('kit: hangar builds as cpp and browser, and both drivers run', seven.built && seven.cpp.length === total && seven.ts.length === total, seven.why)
  check('kit: C++ and TS paint the same kit-drawn bytes at 720, 1440 and 2160 rows', seven.cpp.length === total && seven.cpp.equals(seven.ts))
  check('kit: and say the same elements and ScreenDoc', seven.cppText !== '' && seven.cppText === seven.tsText)
  const [elements, docs] = (() => { try { return seven.cppText.trim().split('\n').map((l) => JSON.parse(l)) } catch { return [[], []] } })()
  check('kit: each ScreenDoc names the kit\'s digest, the one ui kit says', docs.length > 0 && docs.every((d) => d.kit === first?.digest), JSON.stringify(docs.map((d) => d.kit)))
  check('kit: picks still work on ui: elements: each has its id, type and rect', elements.length > 10 && elements.every((e) => e.id.startsWith('ui:') && e.rect.length === 4) && elements.some((e) => e.type === 'slot'), JSON.stringify(elements.slice(0, 2)))
  const header = (() => { try { return readFileSync(join(seven.cppDir, 'molten_ui.hpp'), 'utf8') } catch { return '' } })()
  check('kit: molten_ui.hpp carries the recipe (mol_kit) and says MOLTEN_UI_KIT, with no marks left', header.includes('namespace mol_kit') && header.includes('#define MOLTEN_UI_KIT 1') && !header.includes('/*KIT'))
  const js = (() => { try { return readFileSync(join(seven.web, 'molten.js'), 'utf8') } catch { return '' } })()
  check('kit: molten.js carries the painter, with no marks left', js.includes('kit_from') && !js.includes('/*KIT'))

  // Seeds and families: the same seed is the same bytes, another seed or family is another picture.
  const again = shots(game('again'), 'again', [[1280, 720]], ['down'])
  check('kit: the same seed, built again, paints the same bytes', again.cpp.length > 0 && again.cpp.equals(seven.cpp.subarray(0, 1280 * 720 * 4)))
  const eight = shots(game('eight', 'scifi', 8), 'eight', [[1280, 720]], ['down'])
  const fantasy = shots(game('fantasy', 'fantasy', 7), 'fantasy', [[1280, 720]], ['down'])
  const pixel = shots(game('pixel', 'pixel', 7), 'pixel', [[1280, 720]], ['down'])
  const differs = (a, b) => { let n = 0; for (let i = 0; i < Math.min(a.length, b.length); i += 4) if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) n += 1; return n }
  const seedDiff = differs(eight.cpp, again.cpp), famDiff = differs(fantasy.cpp, again.cpp), pixDiff = differs(pixel.cpp, again.cpp)
  check('kit: seed 8 paints another picture than seed 7, and fantasy and pixel others again', seedDiff > 500 && famDiff > 500 && pixDiff > 500 && differs(fantasy.cpp, pixel.cpp) > 500, JSON.stringify({ seedDiff, famDiff, pixDiff }))
  check('kit: each, C++ and TS the same', [eight, fantasy, pixel].every((s) => s.built && s.cpp.length > 0 && s.cpp.equals(s.ts) && s.cppText === s.tsText), [eight, fantasy, pixel].map((s) => s.why).join(' ').slice(0, 600))

  // Crisp at every size: the kit draws frames, never text, so a glyph's edge stays a pixel or so however big it is drawn.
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
  const text = elements.find((e) => e.id === 'ui:Radio.tower.text1')
  const edges = sizes.map(([w, h]) => {
    const got = edge(seven.cpp, offset, w, text?.rect ?? [0, 0, 1, 1], h / 2160)
    offset += w * h * 4
    return got
  })
  check('kit: text over a kit\'s scanned fill is crisp at 720, 1440 and 2160 rows (its edge share falls as it grows)', edges.every((e) => e.inked > 50) && edges[1].share < edges[0].share && edges[2].share < edges[1].share && edges[2].share < edges[0].share * 0.5, JSON.stringify(edges))

  // A game with no kit: its runtimes carry none of it.
  const plain = join(dir, 'plain')
  mkdirSync(plain, { recursive: true })
  copyFileSync(join(compiler, 'examples/ui/station.mol'), join(plain, 'station.mol'))
  run(plain, 'build', '--target', 'cpp', 'station.mol', '-o', join(plain, 'cpp'))
  run(plain, 'build', '--target', 'browser', 'station.mol', '-o', join(plain, 'web'))
  const plainHeader = (() => { try { return readFileSync(join(plain, 'cpp/molten_ui.hpp'), 'utf8') } catch { return '' } })()
  const plainJs = (() => { try { return readFileSync(join(plain, 'web/molten.js'), 'utf8') } catch { return '' } })()
  check('kit: a game on the layer with no kit gets M17\'s runtimes: no mol_kit, no kit_use, no marks', plainHeader.includes('namespace mol_ui') && !plainHeader.includes('mol_kit') && !plainHeader.includes('kit_') && !plainHeader.includes('/*KIT') && plainJs.length > 0 && !plainJs.includes('kit_') && !plainJs.includes('/*KIT'))

  // --- assets and support. ---
  // The catalog is found from the game's folder up, as a level's generators are: this one carries keel/ui alone.
  mkdirSync(join(main, 'catalog'), { recursive: true })
  mkdirSync(join(main, 'packages/ui'), { recursive: true })
  writeFileSync(join(main, 'catalog/catalog.json'), JSON.stringify({ schema: 'keel-engine-module-catalog@1', version: '0.1.1', modules: [{ id: 'keel/ui', version: '0.2.0', sourceRepository: { url: 'https://github.com/keel-web3/keel-engine', revision: null, path: 'packages/ui' } }] }))
  copyFileSync(join(compiler, '../packages/ui/generators.json'), join(main, 'packages/ui/generators.json'))
  rmSync(kits, { recursive: true, force: true })
  const assets = json(run(main, 'assets', 'hangar.mol', '--json'))
  const recipe = assets?.assets?.find((a) => a.id === 'ui-recipe:keel/ui:kit')
  const sheet = assets?.assets?.find((a) => a.id === 'kit:theme')
  check('kit: assets lists the UI recipe, the theme\'s kit and its 26 pieces, each with a thumbnail path', recipe?.kind === 'ui-recipe' && recipe.thumbnail && sheet?.kind === 'kit' && assets.assets.filter((a) => a.id.startsWith('kit:') && a.id !== 'kit:theme').length === 26, JSON.stringify([recipe, sheet]))
  const drawn = json(run(main, 'assets', 'hangar.mol', '--thumbnail', 'ui-recipe:keel/ui:kit', '--json'))
  const piece = json(run(main, 'assets', 'hangar.mol', '--thumbnail', 'kit:button.focus', '--json'))
  const piece2 = json(run(main, 'assets', 'hangar.mol', '--thumbnail', 'kit:button.focus', '--json'))
  check('kit: --thumbnail draws the recipe\'s each family and a piece, once', drawn?.made === true && existsSync(drawn.thumbnail) && piece?.made === true && existsSync(piece.thumbnail) && piece2?.made === false, JSON.stringify([drawn, piece, piece2]))
  writeFileSync(join(main, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'hangar', entry: 'hangar.mol', prefix: 'hangar', targets: ['steam-mac', 'browser', 'gbc', 'n64'] }))
  const grid = json(run(main, 'support', 'hangar.mol', '--json'))
  const kitOf = (id) => grid?.pipelines?.find((p) => p.id === id)?.ui?.kit
  check('kit: support says nine-slice on vector targets, with the kit\'s digest', kitOf('steam-mac')?.form === 'nine-slice' && kitOf('browser')?.form === 'nine-slice' && kitOf('steam-mac')?.digest === first?.digest && kitOf('steam-mac')?.lowered === true, JSON.stringify(kitOf('steam-mac')))
  check('kit: tiles on tiles-8, counted, with what they drop', kitOf('gbc')?.form === 'tiles' && kitOf('gbc').grid === 8 && kitOf('gbc').tiles > 4 && kitOf('gbc').drops.includes('glow') && kitOf('gbc').lowered === false, JSON.stringify(kitOf('gbc')))
  check('kit: a baked nine-slice on early-3d', kitOf('n64')?.form === 'nine-slice' && kitOf('n64').lowered === false && /baked/.test(kitOf('n64').bitmap ?? ''), JSON.stringify(kitOf('n64')))

  // Catalog and kept pins must not narrow an unsupported version to a supported one.
  const generatorFile = join(main, 'packages/ui/generators.json')
  const generatorText = readFileSync(generatorFile, 'utf8')
  for (const version of ['4294967297', '1-extra']) {
    const manifest = JSON.parse(generatorText)
    manifest.generators[0].version = version
    writeFileSync(generatorFile, JSON.stringify(manifest))
    for (const command of [['check', 'hangar.mol'], ['ui', 'kit', 'hangar.mol']]) {
      const result = run(main, ...command, '--json')
      check(`kit: ${command[0]} refuses catalog version ${version} without narrowing`, result.status !== 0 && json(result)?.diagnostics?.some((d) => d.code === 'MOL0807' && d.severity === 'error'), result.stdout)
    }
  }
  const entry = join(main, 'hangar.mol'), entryText = readFileSync(entry, 'utf8')
  const manifest = JSON.parse(generatorText)
  manifest.generators[0].version = '2'
  manifest.generators[0].kept = [{ version: '4294967297' }]
  writeFileSync(generatorFile, JSON.stringify(manifest))
  writeFileSync(entry, entryText.replace('kit = scifi', 'kit = scifi\n  version = 1'))
  const kept = run(main, 'check', 'hangar.mol', '--json')
  check('kit: a wrapped kept version cannot authorize the saved version', kept.status !== 0 && json(kept)?.diagnostics?.some((d) => d.code === 'MOL0807' && d.severity === 'error'), kept.stdout)
  writeFileSync(generatorFile, generatorText)
  writeFileSync(entry, entryText)

}
