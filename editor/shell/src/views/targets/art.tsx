// Machine art: a target's art as its build ships it, before and after its art rules, what the rules say and why, and
// where the target stands (tools, owner files, proven). The art comes from `molten art`. [private]
import { derived, effect, onMount, state } from 'weft'
import { status, ipc } from '../../store'
import { drawMesh, paint, type Look, type Mesh, type Picture, type Side } from './draw'
import { arts, classLabel, gameReach, hasPictures, loadArt, loadMachines, machineStand, machines, pick, picked, type Art, type Machine } from './live'

const compare = state<'both' | 'before' | 'after'>('both')
const mb = (n: number) => (n >= 1e6 ? `${(n / 1e6).toFixed(n >= 1e7 ? 0 : 1)} MB` : `${Math.max(1, Math.round(n / 1e3))} KB`)

/** A picture at a whole scale. */
function Pic({ p, scale, label }: { p: Picture; scale: number; label?: string }) {
  let c: HTMLCanvasElement | undefined
  onMount(() => paint(c!, p, scale))
  return (
    <figure class="ma-fig">
      <canvas ref={c} class={`ma-px${p.name === 'backdrop' ? '' : ' ma-grey'}`} data-testid={`art-pic-${p.name}`} />
      {label && <figcaption>{label}</figcaption>}
    </figure>
  )
}

/** A ship turning, drawn as the machine drew it, at the machine's own resolution and shown four times as big. */
function Turn({ mesh, page, full, look }: { mesh: Mesh; page: Picture | null; full: number; look: Look }) {
  let c: HTMLCanvasElement | undefined
  onMount(() => {
    const g = c!.getContext('2d')!, img = g.createImageData(c!.width, c!.height)
    let angle = 0.6, raf = 0, last = 0
    const draw = () => { drawMesh(img, mesh, page, full, look, angle); g.putImageData(img, 0, 0) }
    const frame = (t: number) => {
      raf = requestAnimationFrame(frame)
      if (t - last < 50) return
      last = t
      angle += 0.04
      draw()
    }
    draw()
    // It turns only while it's on screen: a hidden view or a scrolled-away ship costs nothing.
    const seen = new IntersectionObserver(([e]) => {
      cancelAnimationFrame(raf)
      raf = e.isIntersecting ? requestAnimationFrame(frame) : 0
    })
    seen.observe(c!)
    return () => { seen.disconnect(); cancelAnimationFrame(raf) }
  })
  return <canvas ref={c} width={120} height={90} class="ma-px ma-turn" data-testid="art-turn" />
}

const lookOf = (id: string, after: boolean): Look => (!after ? 'flat' : id === 'ps1' ? 'ps1' : id === 'n64' ? 'n64' : 'flat')

/** One side: before (no rules, the same picture brought down) or after (the machine's own rules). */
export function SideView({ a, which, title }: { a: Art; which: 'before' | 'after'; title?: string }) {
  const s = () => a[which] as Side
  const meshes = () => (s().meshes ?? []).filter((m) => !m.name.endsWith(' far'))
  return (
    <div class="ma-side" data-testid={`art-${which}`}>
      <div class="ma-cap">{title ?? (which === 'before' ? 'Before: one picture brought down to the machine' : a.rules ? 'After: made by this machine\'s own rules' : 'Now (no rules yet, so the same as before)')}</div>
      {meshes().length > 0 && which === 'after' && a.rules && <div class="dim3 ma-note">The editor's sketch of how the machine draws these. The emulator is the real reference.</div>}
      {meshes().length > 0 && (
        <div class="ma-row">
          {meshes().map((m) => <figure key={m.name} class="ma-fig"><Turn mesh={m} page={m.page !== undefined ? s().pages?.[m.page] ?? null : null} full={s().full ?? 255} look={lookOf(a.target, which === 'after' && m.page !== undefined)} /><figcaption>{m.name} · {m.tris} triangles</figcaption></figure>)}
        </div>
      )}
      {s().backdrop && <div class="ma-row"><Pic p={s().backdrop} scale={1} label={`Backdrop · ${s().backdrop.tiles} tiles`} /></div>}
      <div class="ma-row">
        {s().sprites.map((p) => <Pic key={p.name} p={p} scale={meshes().length ? 2 : 3} label={`${p.name} · ${p.views} view${p.views === 1 ? '' : 's'}${p.tiles ? ` · ${p.tiles} tiles` : ''}`} />)}
      </div>
      {(s().pages?.length ?? 0) > 0 && <div class="ma-row">{s().pages!.map((p, i) => <Pic key={i} p={p} scale={2} label={`${p.name} texture page · ${p.width}×${p.height}`} />)}</div>}
    </div>
  )
}

const colourWords: Record<string, string> = {
  rgb555: '15-bit colour: 32 levels of red, green and blue.',
  nes: 'Colours are picked from the NES\'s own fixed table of 54, by hue and brightness, never mixed.',
  dmg: 'Four greys, picked by brightness.',
  sms: '64 colours: 4 levels a channel.',
  gg: '4096 colours: 16 levels a channel.',
  rgb888: 'Full colour.',
}
/** The profile's art rules, field by field, in plain words. */
function rulesInWords(a: Art): string[] {
  const r = a.art ?? {}, out: string[] = []
  if (r.colour) out.push(colourWords[r.colour] ?? `Colour model: ${r.colour}.`)
  const s = r.sprite
  if (s) {
    out.push(`Sprites are drawn pixel by pixel from the ship, not shrunk from a render: a pixel fills when ${s.cover} of its 16 samples land on the ship, and lone pixels are cleaned up.`)
    if (s.outline === 'outside') out.push('A one-pixel dark outline goes round the outside, so a ship reads on any background.')
    out.push(`Light comes from the top left. Pixels lit below ${s.shadow} of 255 go into shadow${Number(s.rim) < 256 ? `, and edges lit above ${s.rim} are picked out` : ''}.`)
    out.push(`Each sprite has 3 colours and clear: the outline, the body, and the ${s.accent === 'trim' ? 'trim stripe' : 'engine glow'} as the accent.`)
  }
  const b = r.backdrop
  if (b) {
    out.push(`The background is ${b.width} by ${b.height} tiles of nebula and stars, dithered in a fixed pattern, at most ${b.tiles} different tiles.`)
    out.push(b.attr === 8 ? 'Colour can change every tile (8 by 8 pixels), as the GBC\'s attribute map allows.' : `Colour can only change every ${b.attr} by ${b.attr} pixels, as the machine's attribute table allows.`)
    out.push(`${b.nebulae} cloud palettes come from the ship's own colours.`)
  }
  const t = r.texture
  if (t) {
    out.push(`Each ship gets one ${t.page} by ${t.page} texture page of ${t.colours} colours: plating in ${t.panel}-pixel panels, rivets, hazard stripes and glass${t.grime ? ', with some grime' : ''}.`)
    out.push('The page carries only detail, in grey. The part\'s colour rides on each corner of a triangle, lit there, as these machines tinted one texture many ways.')
    if (t.dither) out.push(`Colours are cut down with an ordered dither (strength ${t.dither}).`)
  }
  if (a.target === 'ps1') out.push('Drawn as the PS1 drew: textures neither filtered nor corrected for depth (they swim), no depth buffer, dithered down to 15-bit.')
  if (a.target === 'n64') out.push('Drawn as the N64 drew: textures filtered and corrected for depth, Gouraud light, and fog far away.')
  return out
}

/** Tools, owner files, emulator and what's been proven. */
function Standing({ m }: { m: Machine }) {
  const installing = state(false)
  const install = async () => {
    installing.value = true
    const r = await ipc.invoke('play-install', m.id)
    installing.value = false
    status.value = r?.error ? `Couldn't install for ${m.label}: ${r.error}` : `Installed what ${m.label} needs`
    loadMachines()
  }
  const reach = derived(() => gameReach(m)), st = derived(() => machineStand(m))
  return (
    <div class="ma-stand" data-testid="art-standing">
      {reach.value && (
        <>
          <div class="sec"><span>This game</span></div>
          <ul class="ma-list" data-testid="art-game">
            <li class={reach.value.ok ? '' : 'ma-ask'}>{reach.value.long}</li>
            {!reach.value.ok && m.example && <li>See how in KEEL's <span class="mono">{m.example}</span>.</li>}
          </ul>
        </>
      )}
      <div class="sec"><span>This machine</span></div>
      <ul class="ma-list">
        <li data-testid="art-build">{st.value.builds}.</li>
        {m.need.length > 0 && (
          <li>
            Needs {m.need.map((x) => x.name).join(' and ')}, which KEEL can fetch.{' '}
            <button class="btn" data-testid="art-install" disabled={installing.value} onClick={install}>{installing.value ? 'Installing…' : `Install · ${mb(m.need.reduce((a, x) => a + x.bytes, 0))}`}</button>
          </li>
        )}
        {m.emulator && <li>{m.viewport ? 'Its builds play here, in the viewport.' : m.emulator.exe ? `Its builds play here in ${m.emulator.name}.` : m.emulator.fetch ? `Play gets ${m.emulator.fetch.name} the first time.` : `${m.emulator.why || 'Nothing plays its builds here yet'}, so Build makes the file only.`}</li>}
        {m.testerFiles.map((f) => (
          <li key={f.file} class={f.have ? '' : 'ma-ask'} data-testid={`art-file-${f.file}`}>
            {f.have ? `Has your ${f.file}.` : <>Its emulator test needs <b>{f.file}</b>, from your own console. Only you can supply it: KEEL never downloads it, and it stays on this computer. Put it at <span class="mono">{m.testerFolder}/{f.file}</span>.{' '}
              <button class="btn ghost" data-testid="art-files-open" onClick={() => ipc.invoke('tester-folder-open', m.id, f.file)}>Open the folder</button></>}
          </li>
        ))}
        {m.proven.length > 0 ? m.proven.map((p) => <li key={p} class="ma-ok">Proven by KEEL's own test: {p}.</li>) : <li class="dim3">KEEL hasn't proven it on an emulator yet.</li>}
      </ul>
    </div>
  )
}

export const artHead = () => <span class="st live">from molten art</span>

export function MachineArt() {
  onMount(() => { if (!machines.value.length) loadMachines() })
  effect(() => { if (picked.value) loadArt(picked.value) })
  const m = derived(() => machines.value.find((x) => x.id === picked.value) ?? null)
  const a = derived(() => { const v = arts.value[picked.value]; return v && v !== 'loading' ? v : null })
  const loading = derived(() => arts.value[picked.value] === 'loading')
  // A game with no section for the machine's cut makes no art for it: there's nothing to make or show.
  const uncut = derived(() => !!m.value && gameReach(m.value)?.ok === false)
  return (
    <div class="pb ma" data-testid="machine-art">
      <div class="scrub">
        <select aria-label="Target" data-testid="art-target" value={picked.value} onChange={(e: Event) => pick((e.currentTarget as HTMLSelectElement).value)}>
          {machines.value.map((x) => <option key={x.id} value={x.id} selected={x.id === picked.value}>{x.label}{hasPictures(x.cls) ? '' : ' (no pictures yet)'}</option>)}
        </select>
        <div class="fseg">
          {(['both', 'before', 'after'] as const).map((k) => <button key={k} class={compare.value === k ? 'on' : ''} data-testid={`art-compare-${k}`} onClick={() => { compare.value = k }}>{k === 'both' ? 'Side by side' : k === 'before' ? 'Before' : 'After'}</button>)}
        </div>
        <button class="btn ghost" title="Make it again from the game and the profile" data-testid="art-again" onClick={() => loadArt(picked.value, true)}>↻</button>
      </div>
      {uncut.value && <p class="note dim3" data-testid="art-uncut">No art for this machine until the game is cut for it.</p>}
      {!uncut.value && loading.value && <p class="note">Making the art…</p>}
      {!uncut.value && a.value?.error && <p class="note ma-ask" data-testid="art-error">{a.value.error}</p>}
      {!uncut.value && a.value && !a.value.error && (
        <>
          <div class="ma-title">
            <b>{a.value.label}</b><span class="dim">{a.value.art?.style ?? classLabel[a.value.class] ?? a.value.class}</span>
            <span class={a.value.rules ? 'pass' : 'pass n'} data-testid="art-rules-state">{a.value.rules ? 'Has its own art rules' : 'No art rules yet'}</span>
          </div>
          {a.value.example && <p class="note ma-ask" data-testid="art-example">{a.value.reason} Showing KEEL's example game <span class="mono">{a.value.entry}</span> instead.</p>}
          {!a.value.example && (a.value.sections?.length ?? 0) > 0 && <p class="note" data-testid="art-sections">Built from: <span class="mono">{a.value.sections!.map((x) => `target ${x}`).join(' + ')}</span></p>}
          {!a.value.example && a.value.sectionNote && <p class="note dim3" data-testid="art-section-note">Tip: {a.value.sectionNote}.</p>}
          {a.value.shown === false ? (
            <p class="note" data-testid="art-none">{classLabel[a.value.class] ?? a.value.class} targets have no picture here yet. Their art rules come later in the art-by-machine work.</p>
          ) : (
            <div class={`ma-sides ${compare.value}`}>
              {compare.value !== 'after' && <SideView a={a.value} which="before" />}
              {compare.value !== 'before' && <SideView a={a.value} which="after" />}
            </div>
          )}
          <div class="sec"><span>{a.value.rules ? 'Its rules, and why' : 'Its rules'}</span></div>
          {a.value.rules ? (
            <>
              <ul class="ma-list" data-testid="art-rules">{rulesInWords(a.value).map((line) => <li key={line}>{line}</li>)}</ul>
              {a.value.art?.why && <p class="note ma-why" data-testid="art-why"><b>Why:</b> {a.value.art.why}.</p>}
            </>
          ) : (
            <p class="note">This machine's art rules aren't written yet, so its art is the same picture brought down to its limits. GBC, NES, PS1 and N64 have theirs so far.</p>
          )}
        </>
      )}
      {m.value && <Standing m={m.value} />}
    </div>
  )
}
