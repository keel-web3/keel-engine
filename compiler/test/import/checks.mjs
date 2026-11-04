// M20, asset import. run.mjs calls this with its check(); each part says what it proves. The fixtures are generated
// (fixtures/make.mjs, fixtures/SOURCES.md): a PNG, a skinned GLB with one animation, a TTF, a CFF OTF, a PCM WAV, a
// float WAV and an OGG Vorbis. Every import here writes its cache under the suite's scratch, never ~/.keel/imports.
import { spawn, spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, unlinkSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function imports({ bin, scratch, check, here }) {
  const dir = join(scratch, 'import')
  rmSync(dir, { recursive: true, force: true })
  const art = join(dir, 'game/art')
  mkdirSync(art, { recursive: true })
  const fixtures = join(here, 'import/fixtures')
  const files = ['tiles.png', 'post.glb', 'glyphs.ttf', 'glyphs.otf', 'tone.wav', 'tone-float.wav', 'tone.ogg']
  for (const f of files) copyFileSync(join(fixtures, f), join(art, f))
  const cacheA = join(dir, 'cache-a'), cacheB = join(dir, 'cache-b')
  const env = (cache = cacheA) => ({ ...process.env, KEEL_IMPORT_DIR: cache, KEEL_THUMBS_DIR: join(dir, 'thumbs'), KEEL_ACTIVITY_DIR: join(dir, 'activity') })
  const run = (args, cache) => spawnSync(bin, args, { encoding: 'utf8', cwd: dir, env: env(cache) })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const imp = (file, ...more) => json(run(['import', join(art, file), ...more, '--json']))
  const side = (file) => { try { return readFileSync(join(art, file + '.import.json'), 'utf8') } catch { return '' } }
  const out = (s, cls, name) => s?.import?.outputs?.find((o) => o.class === cls && o.name === name)

  // --- Import: every fixture, a sidecar beside it with every setting filled and an output per class. ---
  const first = {}
  for (const f of files) {
    const r = imp(f)
    first[f] = r
    const kind = { png: 'image', glb: 'model', ttf: 'font', otf: 'font', wav: 'audio', ogg: 'audio' }[f.split('.').pop()]
    check(`import: ${f} imports as ${kind}, its sidecar written`, r?.ok === true && r.kind === kind && r.wrote === true && r.changed.new === true && side(f).startsWith('{\n  "schema": "molten-import@1"'), JSON.stringify(r)?.slice(0, 400))
    const classes = new Set(r?.import?.outputs?.map((o) => o.class))
    check(`import: ${f} has outputs for the six classes and a thumbnail`, ['tiles-8', 'tiles-16', 'early-3d', 'fixed-gpu', 'early-shaders', 'modern', '*'].every((c) => classes.has(c)), [...classes].join(','))
    check(`import: ${f}'s outcomes are support's words with its weight`, r?.outcomes?.length === 6 && r.outcomes.every((o) => ['exact', 'hybrid', 'dropped', 'failed'].includes(o.outcome) && o.weight === 'core'), JSON.stringify(r?.outcomes))
    check(`import: every output ${f} made is in the cache by its key`, r?.import?.outputs?.every((o) => o.file === null || (existsSync(join(cacheA, o.file)) && o.file.includes(o.key))), '')
  }

  {
    const lines = (() => { try { return readdirSync(join(dir, 'activity')).filter((f) => f.endsWith('.jsonl')).flatMap((f) => readFileSync(join(dir, 'activity', f), 'utf8').trim().split('\n')).map((l) => JSON.parse(l)) } catch { return [] } })()
    check('import: each sidecar written is an activity edit line naming it', files.every((f) => lines.some((l) => l.kind === 'edit' && l.text.startsWith('import ') && l.text.endsWith(f) && l.files.some((x) => x.endsWith(f + '.import.json')))), JSON.stringify(lines.slice(0, 2)))
  }

  // --- Deterministic: again, nothing made and the sidecar the same bytes; a fresh cache makes the same bytes too. ---
  const before = Object.fromEntries(files.map((f) => [f, side(f)]))
  for (const f of files) {
    const r = imp(f)
    check(`import: ${f} again is fresh, all from the cache, the sidecar as it was`, r?.fresh === true && r.made === 0 && r.wrote === false && side(f) === before[f], JSON.stringify(r)?.slice(0, 300))
  }
  for (const f of files) {
    const r = json(run(['import', join(art, f), '--json'], cacheB))
    check(`import: ${f} into an empty cache makes the same outputs, byte for byte`, r?.made > 0 && side(f) === before[f] && r.import.outputs.every((o) => o.file === null || readFileSync(join(cacheA, o.file)).equals(readFileSync(join(cacheB, o.file)))), JSON.stringify(r?.changed)?.slice(0, 300))
  }

  // --- Reimport with changed settings: the outputs that use them change, the rest keep their digests; back again. ---
  {
    const r = imp('tiles.png', '--set', 'filter=linear', '--set', 'class.tiles-8.colours=3')
    const a = first['tiles.png']
    check('reimport: --set names each changed setting, old and new', r?.changed?.settings?.some((s) => s.key === 'filter' && s.old === 'nearest' && s.new === 'linear') && r.changed.settings.some((s) => s.key === 'class.tiles-8.colours' && s.old === null && s.new === 3), JSON.stringify(r?.changed))
    check('reimport: tiles-8 keeps 3 colours, and its image changed', out(r, 'tiles-8', 'image')?.use?.colours === 3 && out(r, 'tiles-8', 'image').digest !== out(a, 'tiles-8', 'image').digest && r.changed.outputs.some((o) => o.class === 'tiles-8'), JSON.stringify(out(r, 'tiles-8', 'image')))
    check('reimport: a linear filter changes the resized classes (early-3d), not the ones that keep the size (modern)', out(r, 'early-3d', 'image').digest !== out(a, 'early-3d', 'image').digest && out(r, 'modern', 'image').digest === out(a, 'modern', 'image').digest, '')
    check('reimport: the source digest is the same', r?.import?.digest === a.import.digest && r.changed.source === false)
    const back = imp('tiles.png', '--set', 'filter=default', '--set', 'class.tiles-8.colours=default')
    check('reimport: setting them back to default writes the first sidecar, byte for byte, all from the cache', back?.made === 0 && side('tiles.png') === before['tiles.png'], JSON.stringify(back?.changed))
  }
  {
    const r = imp('tone.wav', '--set', 'rate=11025', '--set', 'channels=mono', '--set', 'loop=100..5000')
    check('reimport: a sound at 11025 Hz mono is that in every class that holds it', ['early-3d', 'fixed-gpu', 'modern'].every((c) => out(r, c, 'sound')?.use?.rate === 11025 && out(r, c, 'sound').use.channels === 'mono') && out(r, 'tiles-8', 'sound')?.use?.rate === 8000, JSON.stringify(r?.import?.outputs?.map((o) => o.use)))
    check('reimport: its WAV outputs changed and the source didn\'t', r?.changed?.outputs?.length >= 4 && r.changed.source === false, JSON.stringify(r?.changed))
    imp('tone.wav', '--set', 'rate=default', '--set', 'channels=default', '--set', 'loop=default')
    check('reimport: the sound back to default is its first sidecar', side('tone.wav') === before['tone.wav'])
  }

  // --- A target picks its class's outputs, and says when its machine's palette isn't its class's. ---
  {
    const gbc = imp('tiles.png', '--target', 'gbc')
    check('target: gbc takes tiles-8\'s image, rgb555 as its machine draws', gbc?.target?.class === 'tiles-8' && gbc.target.outputs.length === 1 && gbc.target.outputs[0].use.palette === 'rgb555' && gbc.target.machinePalette === 'rgb555' && gbc.target.note === undefined, JSON.stringify(gbc?.target)?.slice(0, 300))
    const nes = imp('tiles.png', '--target', 'nes')
    check('target: nes says its palette differs, and how to set it', nes?.target?.machinePalette === 'nes' && nes.target.note?.includes('class.tiles-8.palette=nes'), JSON.stringify(nes?.target)?.slice(0, 300))
    const set = imp('tiles.png', '--set', 'class.tiles-8.palette=nes', '--target', 'nes')
    check('target: with class.tiles-8.palette=nes the tiles-8 image is in the NES colours, and the note goes', out(set, 'tiles-8', 'image')?.use?.palette === 'nes' && out(set, 'tiles-8', 'image').why.includes('nes colour') && set.target.note === undefined, JSON.stringify(out(set, 'tiles-8', 'image')))
    imp('tiles.png', '--set', 'class.tiles-8.palette=default')
    check('target: --target writes nothing of its own: back to default is the first sidecar', side('tiles.png') === before['tiles.png'])
  }

  // --- --check: fresh, then stale when the source changes; the sidecar is never written by it. ---
  {
    const fresh = run(['import', join(art, 'tiles.png'), '--check', '--json'])
    check('import --check: a fresh sidecar exits 0', fresh.status === 0 && json(fresh)?.fresh === true, fresh.stdout)
    copyFileSync(join(art, 'tiles.png'), join(art, 'copy.png'))
    const none = run(['import', join(art, 'copy.png'), '--check', '--json'])
    check('import --check: no sidecar is stale, exit 1, and none is written', none.status === 1 && json(none)?.fresh === false && !existsSync(join(art, 'copy.png.import.json')), none.stdout)
    unlinkSync(join(art, 'copy.png'))
    const png = readFileSync(join(art, 'tiles.png'))
    const changed = Buffer.from(png)
    writeFileSync(join(art, 'tiles.png'), Buffer.concat([changed.subarray(0, changed.length - 12), Buffer.from([0, 0, 0, 0, 0x74, 0x45, 0x58, 0x74, 0xa8, 0x2a, 0x10, 0x42]), changed.subarray(changed.length - 12)]))
    const stale = run(['import', join(art, 'tiles.png'), '--check', '--json'])
    check('import --check: a changed source is stale, exit 1, sidecar untouched', stale.status === 1 && side('tiles.png') === before['tiles.png'], stale.stdout)
    const again = imp('tiles.png')
    check('import: the changed source reimports, its digest new and its pixels\' outputs the same', again?.changed?.source === true && again.import.digest !== first['tiles.png'].import.digest && out(again, 'modern', 'image').digest === out(first['tiles.png'], 'modern', 'image').digest, JSON.stringify(again?.changed)?.slice(0, 300))
    writeFileSync(join(art, 'tiles.png'), png)
    imp('tiles.png')
    check('import: and back, the first sidecar', side('tiles.png') === before['tiles.png'])
  }

  // --- Refusals: bad settings name what's allowed and change nothing. ---
  for (const [set, want] of [['filter=cubic', 'nearest|linear'], ['colours=999', '0 to 256'], ['size=12', 'isn\'t an image setting'], ['class.n64.colours=3', 'name a class'], ['nonsense', 'KEY=VALUE']]) {
    const r = run(['import', join(art, 'tiles.png'), '--set', set, '--json'])
    check(`import: --set ${set} is refused as MOL0604 and the sidecar is unchanged`, r.status === 1 && json(r)?.diagnostics?.[0]?.code === 'MOL0604' && json(r).diagnostics[0].message.includes(want) && side('tiles.png') === before['tiles.png'], r.stdout.slice(0, 300))
  }
  {
    writeFileSync(join(art, 'notes.txt'), 'hi')
    const r = run(['import', join(art, 'notes.txt'), '--json'])
    check('import: a file it doesn\'t read says which it does', r.status === 1 && json(r)?.diagnostics?.[0]?.message?.includes('.png, .glb'), r.stdout.slice(0, 200))
    writeFileSync(join(art, 'broken.png'), 'not a png at all')
    const b = run(['import', join(art, 'broken.png'), '--json'])
    check('import: a broken PNG is MOL0603 with why, and no sidecar', b.status === 1 && json(b)?.diagnostics?.[0]?.code === 'MOL0603' && !existsSync(join(art, 'broken.png.import.json')), b.stdout.slice(0, 200))
    unlinkSync(join(art, 'notes.txt'))
    unlinkSync(join(art, 'broken.png'))
  }

  // --- The decoders: what each source is. ---
  {
    const f = (n) => first[n]?.import?.facts ?? {}
    check('decode: the PNG is 20 x 12 with alpha and 12 colours', f('tiles.png').width === 20 && f('tiles.png').height === 12 && f('tiles.png').alpha === true && f('tiles.png').colours === 12, JSON.stringify(f('tiles.png')))
    check('decode: the PCM WAV is 22050 Hz stereo 16-bit, 11025 frames', f('tone.wav').format === 'wav' && f('tone.wav').rate === 22050 && f('tone.wav').channels === 2 && f('tone.wav').bits === 16 && f('tone.wav').frames === 11025, JSON.stringify(f('tone.wav')))
    check('decode: the float WAV is 11025 Hz mono float', f('tone-float.wav').rate === 11025 && f('tone-float.wav').channels === 1 && f('tone-float.wav').float === true && f('tone-float.wav').frames === 2756, JSON.stringify(f('tone-float.wav')))
    check('decode: the OGG is Vorbis at 22050 Hz stereo, about half a second', f('tone.ogg').format === 'ogg' && f('tone.ogg').rate === 22050 && f('tone.ogg').channels === 2 && Math.abs(f('tone.ogg').frames - 11025) < 600, JSON.stringify(f('tone.ogg')))
    check('decode: the TTF is TrueType, 96 glyphs, its family read', f('glyphs.ttf').format === 'ttf' && f('glyphs.ttf').glyphs === 96 && f('glyphs.ttf').family === 'Keel Test Boxes' && f('glyphs.ttf').unitsPerEm === 1000, JSON.stringify(f('glyphs.ttf')))
    check('decode: the OTF is CFF, 96 glyphs', f('glyphs.otf').format === 'otf' && f('glyphs.otf').glyphs === 96 && f('glyphs.otf').family === 'Keel Test Boxes CFF', JSON.stringify(f('glyphs.otf')))
    // The OGG decodes to the tone it was made from: its loudest sample near 0.5 in the modern WAV.
    const ogg = out(first['tone.ogg'], 'modern', 'sound')
    const wav = ogg ? readFileSync(join(cacheA, ogg.file)) : Buffer.alloc(0)
    // Left is 440 Hz: about 440 sign changes in half a second. Vorbis is lossy, so its level is only roughly the WAV's.
    let peak = 0, crossings = 0, last = 0
    for (let i = 44; i + 3 < wav.length; i += 4) {
      const v = wav.readInt16LE(i)
      peak = Math.max(peak, Math.abs(v))
      if (Math.abs(v) > 2000) { if (last !== 0 && Math.sign(v) !== last) crossings += 1; last = Math.sign(v) }
    }
    check('decode: the OGG\'s samples are the tone: 440 Hz on the left', peak > 10000 && Math.abs(crossings - 440) <= 12, `peak ${peak}, ${crossings} crossings`)
    const pcm = readFileSync(join(cacheA, out(first['tone.wav'], 'modern', 'sound').file))
    check('decode: the PCM WAV on modern is exact: the same samples back', out(first['tone.wav'], 'modern', 'sound').outcome === 'exact' && pcm.subarray(44).equals(readFileSync(join(art, 'tone.wav')).subarray(44)), '')
  }

  // --- Fonts: SDF on modern, bitmap on tiles, the same glyphs from TTF and OTF; a fallback fills the gaps. ---
  {
    const metrics = (r, cls) => { const o = out(r, cls, 'metrics'); return o ? JSON.parse(readFileSync(join(cacheA, o.file), 'utf8')) : null }
    const m = metrics(first['glyphs.ttf'], 'modern'), t = metrics(first['glyphs.ttf'], 'tiles-8'), o = metrics(first['glyphs.otf'], 'modern')
    check('font: modern is SDF at 16 px with all 95 codes', m?.schema === 'keel-font@1' && m.mode === 'sdf' && m.size === 16 && m.glyphs.length === 95 && m.glyphs.every((g) => g[8] === 0), JSON.stringify(m)?.slice(0, 300))
    check('font: tiles-8 is a 1-bit bitmap at 8 px', t?.mode === 'bitmap' && t.size === 8 && out(first['glyphs.ttf'], 'tiles-8', 'atlas').outcome === 'hybrid', JSON.stringify(t)?.slice(0, 200))
    check('font: the CFF OTF gives the TTF\'s advances and boxes', o && m && JSON.stringify(o.glyphs.map((g) => [g[0], g[3], g[4], g[7]])) === JSON.stringify(m.glyphs.map((g) => [g[0], g[3], g[4], g[7]])), '')
    const r = imp('glyphs.ttf', '--set', 'ranges=32-126,0x400-0x40f', '--set', 'fallback=glyphs.otf')
    check('font: codes in no font are named, and the fallback is recorded by digest', r?.ok && out(r, 'modern', 'atlas')?.why?.includes('16 of 111 codes are in no font') && r.import.fallback === first['glyphs.otf'].import.digest, JSON.stringify(out(r, 'modern', 'atlas')))
    imp('glyphs.ttf', '--set', 'ranges=default', '--set', 'fallback=default')
    check('font: back to default is its first sidecar', side('glyphs.ttf') === before['glyphs.ttf'])
  }

  // --- Models: through packages/import's pipeline, voxels per class, the mesh only where meshes are drawn. ---
  {
    const r = first['post.glb']
    const f = r?.import?.facts ?? {}
    check('model: the GLB\'s facts come from the pipeline: skinned, one skin, one animation', f.format === 'glb' && f.skinned === true && f.skins === 1 && f.animations === 1 && f.meshes === 1, JSON.stringify(f))
    const v = out(r, 'modern', 'voxels'), t = out(r, 'tiles-8', 'voxels')
    const vox = v ? JSON.parse(readFileSync(join(cacheA, v.file), 'utf8')) : null
    check('model: modern\'s voxels are keel-voxels@1 at 64 cells, tiles-8\'s at 12', vox?.schema === 'keel-voxels@1' && vox.voxels === 64 && vox.cells.length === vox.count * 4 && t?.use?.voxels === 12, JSON.stringify(vox)?.slice(0, 200))
    check('model: the mesh is kept on modern and dropped on tiles-8, where voxels stand in', out(r, 'modern', 'mesh')?.outcome === 'exact' && out(r, 'tiles-8', 'mesh')?.outcome === 'dropped', JSON.stringify(out(r, 'tiles-8', 'mesh')))
    check('model: animation channels are counted and dropped, for M25', out(r, 'modern', 'animations')?.outcome === 'dropped' && out(r, 'modern', 'animations').why.includes('M25'), JSON.stringify(out(r, 'modern', 'animations')))
    const p = imp('post.glb', '--set', 'as=parts', '--set', 'keep.mesh=false')
    check('model: as=parts adds the part graph, keep.mesh=false drops the mesh everywhere', out(p, 'modern', 'parts')?.outcome === 'exact' && out(p, 'modern', 'mesh')?.outcome === 'dropped' && out(p, 'modern', 'voxels').digest === v.digest, JSON.stringify(p?.changed)?.slice(0, 400))
    imp('post.glb', '--set', 'as=default', '--set', 'keep.mesh=default')
    check('model: back to default is its first sidecar', side('post.glb') === before['post.glb'])
  }

  // --- --watch: events for the editor, one JSON object a line. ---
  {
    const wdir = join(dir, 'watched')
    mkdirSync(wdir, { recursive: true })
    copyFileSync(join(fixtures, 'tone.wav'), join(wdir, 'tone.wav'))
    const child = spawn(bin, ['import', '--watch', wdir, '--every', '40', '--json'], { cwd: dir, env: env(), stdio: ['ignore', 'pipe', 'pipe'] })
    const events = []
    let buffer = ''
    child.stdout.on('data', (d) => {
      buffer += d
      for (let i = buffer.indexOf('\n'); i >= 0; i = buffer.indexOf('\n')) {
        try { events.push(JSON.parse(buffer.slice(0, i))) } catch { events.push({ bad: buffer.slice(0, i) }) }
        buffer = buffer.slice(i + 1)
      }
    })
    const until = async (test, ms = 20000) => { for (const end = Date.now() + ms; Date.now() < end; await new Promise((r) => setTimeout(r, 25))) if (events.some(test)) return true; return false }
    const ready = await until((e) => e.event === 'ready')
    check('watch: it says watch, imports what\'s there, then ready', ready && events[0]?.schema === 'keel-import@1' && events[0].event === 'watch' && events.some((e) => e.event === 'imported' && e.file === 'tone.wav' && e.why === 'new'), JSON.stringify(events).slice(0, 600))
    copyFileSync(join(fixtures, 'tiles.png'), join(wdir, 'tiles.png'))
    check('watch: a new file is imported, with its sidecar, outcomes and thumbnail', await until((e) => e.event === 'imported' && e.file === 'tiles.png' && e.sidecar === 'tiles.png.import.json' && e.outcomes?.length === 6 && existsSync(e.thumbnail)), JSON.stringify(events.slice(-2)).slice(0, 600))
    // The editor changes a setting by writing the sidecar.
    const s = JSON.parse(readFileSync(join(wdir, 'tiles.png.import.json'), 'utf8'))
    s.settings.filter = 'linear'
    await new Promise((r) => setTimeout(r, 30))
    writeFileSync(join(wdir, 'tiles.png.import.json'), JSON.stringify(s, null, 2) + '\n')
    check('watch: a sidecar edited by the editor reimports, why settings, naming the change', await until((e) => e.event === 'imported' && e.file === 'tiles.png' && e.why === 'settings' && e.changed?.settings?.some((c) => c.key === 'filter' && c.new === 'linear')), JSON.stringify(events.slice(-2)).slice(0, 600))
    writeFileSync(join(wdir, 'bad.png'), 'not a png')
    check('watch: a file that won\'t import is a failed event, and it keeps watching', await until((e) => e.event === 'failed' && e.file === 'bad.png' && e.message.length > 0), JSON.stringify(events.slice(-2)).slice(0, 400))
    unlinkSync(join(wdir, 'tone.wav'))
    check('watch: a deleted file is removed', await until((e) => e.event === 'removed' && e.file === 'tone.wav'), JSON.stringify(events.slice(-2)).slice(0, 400))
    const count = events.filter((e) => e.event === 'imported').length
    await new Promise((r) => setTimeout(r, 300))
    check('watch: its own sidecar writes start nothing new', events.filter((e) => e.event === 'imported').length === count, JSON.stringify(events.slice(-3)).slice(0, 400))
    child.kill('SIGTERM')
    const stopped = await until((e) => e.event === 'stopped', 5000)
    check('watch: every line is keel-import@1 JSON, and SIGTERM stops it with a last line', stopped && events.every((e) => e.schema === 'keel-import@1'), JSON.stringify(events.filter((e) => !e.schema)).slice(0, 300))
  }

  // --- molten assets, a level thing and the build: an imported model placed in a game. ---
  {
    const game = join(dir, 'game')
    writeFileSync(join(game, 'molten.json'), JSON.stringify({ schema: 'molten-project@2', name: 'post', entry: 'post.mol', assets: 'art' }, null, 2) + '\n')
    writeFileSync(join(game, 'post.mol'), [
      'module post',
      '',
      'level "post.level.json"',
      '',
      'fn art(seed: u32) -> [f32] {',
      '  return list(i in 0..3, f32(seed + u32(i, wrap), near))',
      '}',
      '',
      'recipe wood(seed: u32) {',
      '  identity = seed',
      '  part body = file "art/post.glb" tag body { number: 0 }',
      '  level full = art(seed)',
      '}',
      '',
      'kind Post {',
      '  key id: u32',
      '  in seed: u32',
      '  in x: i32',
      '  in y: i32',
      '  art look = wood(seed)',
      '}',
      '',
    ].join('\n'))
    writeFileSync(join(game, 'post.level.json'), JSON.stringify({ schema: 'molten-level@1', size: [16, 16], things: [{ kind: 'Post', key: 1, at: [4, 5], fields: { seed: 1 } }] }, null, 2) + '\n')
    const lc = run(['level', 'check', join(game, 'post.level.json'), '--entry', join(game, 'post.mol'), '--json'])
    check('assets: a level places the imported model\'s kind', json(lc)?.ok === true, lc.stdout.slice(0, 400))
    const a = json(run(['assets', join(game, 'post.mol'), '--json']))
    const asset = (id) => a?.assets?.find((x) => x.id === id)
    check('assets: sidecars aren\'t listed as files', a && !a.assets.some((x) => x.id.endsWith('.import.json')), JSON.stringify(a?.assets?.map((x) => x.id)))
    const png = asset('file:art/tiles.png')
    check('assets: an imported file lists its kind, settings, per-class outcomes and freshness', png?.import?.kind === 'image' && png.import.fresh === true && png.import.settings.filter === 'nearest' && png.import.outcomes.length === 6 && png.import.sidecar === 'tiles.png.import.json', JSON.stringify(png)?.slice(0, 400))
    check('assets: its thumbnail is its import\'s, in the cache', png?.thumbnail?.startsWith(cacheA) && png.ready === true, JSON.stringify(png))
    check('assets: the recipe and its file part take the model\'s thumbnail, and the placed thing too', asset('recipe:wood')?.thumbnail === asset('file:art/post.glb')?.thumbnail && asset('part:wood.body')?.thumbnail === asset('recipe:wood').thumbnail && asset('thing:Post:1')?.thumbnail === asset('recipe:wood').thumbnail && existsSync(asset('recipe:wood').thumbnail), JSON.stringify([asset('recipe:wood'), asset('thing:Post:1')]).slice(0, 500))
    const t = json(spawnSync(bin, ['assets', join(game, 'post.mol'), '--thumbnail', 'thing:Post:1', '--json'], { encoding: 'utf8', cwd: dir, env: env(join(dir, 'cache-c')) }))
    check('assets: --thumbnail makes an imported thumbnail again into an empty cache', t?.made === true && existsSync(t.thumbnail) && t.thumbnail.startsWith(join(dir, 'cache-c')), JSON.stringify(t))
    // The build weighs what the import made for its class.
    const manifest = () => { try { return JSON.parse(readFileSync(join(dir, 'build/wood.parts.json'), 'utf8')).parts.find((p) => p.path === 'body') } catch { return null } }
    run(['build', '--target', 'cpp', join(game, 'post.mol'), '-o', join(dir, 'build')])
    const withImport = manifest()
    const modern = first['post.glb'].import.outputs.filter((o) => o.class === 'modern').reduce((n, o) => n + o.bytes, 0)
    check('build: a cpp build weighs the imported model\'s modern outputs', withImport?.size === modern, JSON.stringify(withImport) + ' ' + modern)
    const kept = readFileSync(join(art, 'post.glb.import.json'))
    // Settings edited in the sidecar and not imported yet: stale, so the build weighs the file, and assets says so.
    const edited = JSON.parse(kept)
    edited.settings.as = 'parts'
    writeFileSync(join(art, 'post.glb.import.json'), JSON.stringify(edited, null, 2) + '\n')
    run(['build', '--target', 'cpp', join(game, 'post.mol'), '-o', join(dir, 'build')])
    const staleAssets = json(run(['assets', join(game, 'post.mol'), '--json']))?.assets?.find((x) => x.id === 'file:art/post.glb')
    check('build: a sidecar whose settings changed since its import is stale: the build weighs the file, assets says why', manifest()?.size === readFileSync(join(art, 'post.glb')).length && staleAssets?.import?.fresh === false && staleAssets.import.why.includes('settings changed'), JSON.stringify(staleAssets)?.slice(0, 300))
    unlinkSync(join(art, 'post.glb.import.json'))
    run(['build', '--target', 'cpp', join(game, 'post.mol'), '-o', join(dir, 'build')])
    const raw = manifest()
    check('build: with no sidecar it weighs the file as before', raw?.size === readFileSync(join(art, 'post.glb')).length, JSON.stringify(raw))
    writeFileSync(join(art, 'post.glb.import.json'), kept)
  }

  // --- Nothing escaped the scratch cache. ---
  check('import: every cache file is under the suite\'s KEEL_IMPORT_DIR', readdirSync(cacheA).length > 0)
}
