import { derived, effect, onMount, untrack } from 'weft'
import { interval } from 'weft/browser'
import { Button } from '@weft/warp'
import { edit, group, lastBy, objects } from '../../core'
import { GameTape, onTape, TapeHead } from '../../Tape'
import { go, image } from '../../nav'
import { decide, feed, marks, nodes, paused, picked, pickedName, pickedObject, p, frame, rows, runLoop, say, scrub, situations, timecode, waiting } from './model'
import { ShapeFields } from './shapes'
import { samples } from '../../samples'
import { GameRowFields, GameTables, pickedRow } from './game'

function Glyph({ g }: { g: string }) {
  return (
    <svg class="g" viewBox="0 0 12 12" aria-hidden="true">
      {g === 'ship' && <path d="M6 1l1.2 4L11 8l-3.5-.6L6 11 4.5 7.4 1 8l3.8-3z" fill="currentColor" />}
      {g === 'grp' && <path d="M1 3h10M1 6h10M1 9h10" stroke="currentColor" />}
      {g === 'ball' && <circle cx="6" cy="6" r="4.5" fill="none" stroke="currentColor" />}
      {g === 'scr' && <rect x="1.5" y="2.5" width="9" height="7" fill="none" stroke="currentColor" />}
    </svg>
  )
}

function TreeRow(props: { id: string }) {
  const id = untrack(() => props.id)
  const o = derived(() => objects.get(id) ?? {})
  return (
    <button class="row" data-object={id} aria-selected={picked.value === id ? 'true' : 'false'} onClick={() => { picked.value = id }}>
      <Glyph g={o.value.glyph} />
      <span class="t">{String(o.value.name ?? id)}</span>
      {id === 'ship' && <span class="dot" style="background:var(--ac)"></span>}
      <span class="n">{String(o.value.count ?? o.value.source ?? '')}</span>
    </button>
  )
}

export function SceneTree() {
  return (
    <>
      <div class="pb" style="flex:1.1" data-testid="scene-tree">
        {rows.value.map((id) => <TreeRow key={id} id={id} />)}
        {!samples && <GameTables quiet={rows.value.length > 0} />}
      </div>
      {samples && <Situations />}
    </>
  )
}

/** The mockup's situations: only with samples on. */
function Situations() {
  return (
    <>
      <div class="ph"><b>Situations</b><span class="sp"></span><button class="dim">+ New</button></div>
      <div class="pb" style="flex:1">
        {situations.map((s, i) => (
          <button key={s.t} class="sit" aria-selected={(frame.value === 'fight' ? 0 : frame.value === 'station' ? 1 : 2) === i ? 'true' : 'false'} onClick={() => scrub(s.p)}>
            <img src={image(s.img)} alt="" />
            <span>{s.t}<small>{s.u}</small></span>
          </button>
        ))}
      </div>
    </>
  )
}

export function SceneHead() {
  return <span class="mono dim3">{rows.value.length}</span>
}

export function InspectorHead() {
  return <span class="mono dim3">{String(pickedObject.value?.kind ?? '')}</span>
}

export function ReplayHead() {
  return <>{onTape() ? <TapeHead /> : samples ? <SampleHead /> : null}</>
}

function SampleHead() {
  return (
    <>
      <span class="mono dim">{timecode.value}</span>
      <span class="dim3">drag to scrub</span>
    </>
  )
}

type Tuning = { key: string; label: string; min: number; max: number; step: number; digits: number }
const tuning: Tuning[] = [
  { key: 'engine_heat', label: 'Engine heat', min: 0, max: 1, step: 0.01, digits: 2 },
  { key: 'thrust_floor', label: 'Thrust floor', min: 0, max: 1, step: 0.01, digits: 2 },
  { key: 'speed_cap', label: 'Speed cap', min: 0, max: 1000, step: 10, digits: 0 },
]
type Shown = { key: string; label: string; unit?: string; bar?: boolean }
const liveFields: Shown[] = [{ key: 'speed', label: 'Speed', unit: 'm/s' }, { key: 'altitude', label: 'Altitude', unit: 'km' }, { key: 'shield', label: 'Shield', unit: '%', bar: true }, { key: 'hull', label: 'Hull', unit: '%', bar: true }]
const artFields: Shown[] = [{ key: 'recipe', label: 'Recipe' }, { key: 'seed', label: 'Seed' }, { key: 'role', label: 'Role' }, { key: 'hull_texture_kb', label: 'Hull texture', unit: 'KB' }, { key: 'source', label: 'Source' }, { key: 'count', label: 'Count' }]

/** Says who last changed a value. A value nobody has changed this session is as the file has it. */
function By(props: { path: string }) {
  const path = untrack(() => props.path)
  const by = derived(() => lastBy.get(path))
  return <span class={!by.value ? 'st seed' : by.value.startsWith('agent:') ? 'st agent' : 'st edit'} data-testid={`by-${path}`}>{by.value ?? 'file'}</span>
}

/** A typed number and a rail to drag. Typing commits on Enter or leaving the field; Core's event then sets what shows. */
function TuneField(props: { id: string; f: Tuning }) {
  const { id, f } = untrack(() => ({ id: props.id, f: props.f }))
  const path = `objects/${id}/${f.key}`
  const value = derived(() => Number(objects.get(id)?.[f.key]))
  const show = (v: number) => (Number.isFinite(v) ? v.toFixed(f.digits) : '')
  const clamp = (v: number) => Math.min(f.max, Math.max(f.min, v))
  let input: HTMLInputElement | undefined, rail: HTMLElement | undefined
  const setDirty = (on: boolean) => { if (on) input!.dataset.dirty = '1'; else delete input!.dataset.dirty }
  onMount(() => {
    // Someone else's change waits while you're typing, and shows when you finish.
    effect(() => { const v = value.value; if (!input!.dataset.dirty) input!.value = show(v) })
  })
  const revert = () => { setDirty(false); input!.value = show(value.value) }
  const commit = () => {
    if (!input!.dataset.dirty) return
    const text = input!.value.trim(), v = Number(text)
    if (!text || !Number.isFinite(v)) { revert(); return }
    const next = clamp(v)
    setDirty(false)
    input!.value = show(next)
    if (next !== value.value) edit(path, next)
  }
  const key = (e: KeyboardEvent) => {
    if (e.key === 'Enter') { e.preventDefault(); commit() }
    else if (e.key === 'Escape') { e.preventDefault(); revert(); input!.blur() }
  }
  const snap = (v: number) => Number((Math.round(clamp(v) / f.step) * f.step).toFixed(Math.max(f.digits, 2)))
  const fromPointer = (e: PointerEvent) => {
    const r = rail!.getBoundingClientRect()
    return snap(f.min + ((e.clientX - r.left) / r.width) * (f.max - f.min))
  }
  /** A whole drag is one group, so one undo takes it all back. */
  const down = (e: PointerEvent) => {
    if (e.button !== 0) return
    e.preventDefault()
    rail!.setPointerCapture(e.pointerId)
    rail!.focus()
    const g = group(`Drag ${f.label}`)
    let last = value.value
    const step = (m: PointerEvent) => {
      const v = fromPointer(m)
      if (v === last) return
      last = v
      g.set(path, v)
    }
    const up = () => {
      rail!.removeEventListener('pointermove', step)
      rail!.removeEventListener('pointerup', up)
      rail!.removeEventListener('pointercancel', up)
      g.end()
    }
    rail!.addEventListener('pointermove', step)
    rail!.addEventListener('pointerup', up)
    rail!.addEventListener('pointercancel', up)
    step(e)
  }
  const arrows = (e: KeyboardEvent) => {
    const by = e.key === 'ArrowRight' || e.key === 'ArrowUp' ? 1 : e.key === 'ArrowLeft' || e.key === 'ArrowDown' ? -1 : 0
    if (!by) return
    e.preventDefault()
    const v = snap(value.value + by * f.step)
    if (v !== value.value) edit(path, v)
  }
  const percent = derived(() => ((value.value - f.min) / (f.max - f.min)) * 100)
  return (
    <div class="f tune" data-field={f.key}>
      <span class="l">{f.label}</span>
      <span class="v">
        <span class="rail" ref={rail} role="slider" tabindex="0" aria-label={f.label} aria-valuemin={f.min} aria-valuemax={f.max} aria-valuenow={value.value} data-testid={`rail-${f.key}`} onPointerDown={down} onKeyDown={arrows}><i style={`width:${percent.value}%`}></i></span>
        <input class="num" ref={input} inputmode="decimal" aria-label={f.label} data-testid={`num-${f.key}`} onFocus={() => input!.select()} onInput={() => setDirty(true)} onKeyDown={key} onBlur={commit} />
      </span>
      <By path={path} />
    </div>
  )
}

function ShownField(props: { id: string; f: Shown; live?: boolean }) {
  const { id, f, live } = untrack(() => ({ id: props.id, f: props.f, live: props.live }))
  const value = derived(() => objects.get(id)?.[f.key])
  return (
    <div class="f" data-field={f.key}>
      <span class="l">{f.label}</span>
      <span class="v">
        {f.bar && <span class="rail"><i style={`width:${Number(value.value)}%`}></i></span>}
        <span class="val">{String(value.value)}{f.unit ? ` ${f.unit}` : ''}</span>
      </span>
      {live ? <span class="st live">live</span> : <By path={`objects/${id}/${f.key}`} />}
    </div>
  )
}

/** The picked object's fields. Rows are keyed to the object, so choosing another one builds them fresh. */
function Fields() {
  const has = (key: string) => pickedObject.value?.[key] !== undefined
  const shown = derived(() => ({ id: picked.value, live: liveFields.filter((f) => has(f.key)), tune: tuning.filter((f) => has(f.key)), art: artFields.filter((f) => has(f.key)) }))
  return (
    <>
      <div class="sec" hidden={!shown.value.live.length}><span>Live</span></div>
      <div>{shown.value.live.map((f) => <ShownField key={`${shown.value.id}/${f.key}`} id={shown.value.id} f={f} live />)}</div>
      <div class="sec" hidden={!shown.value.tune.length}><span>Tuning</span></div>
      <div>{shown.value.tune.map((f) => <TuneField key={`${shown.value.id}/${f.key}`} id={shown.value.id} f={f} />)}</div>
      <div class="sec" hidden={!shown.value.art.length}><span>Art</span></div>
      <div>{shown.value.art.map((f) => <ShownField key={`${shown.value.id}/${f.key}`} id={shown.value.id} f={f} />)}</div>
      <ShapeFields />
    </>
  )
}

export function Inspector() {
  onMount(() => { if (samples) runLoop(interval) })
  const about = derived(() => {
    const o = pickedObject.value ?? {}
    return [o.kind && `kind ${o.kind}`, o.tier && `tier ${o.tier}`].filter(Boolean).join(' · ')
  })
  return (
    <>
      {!pickedObject.value && pickedRow.value ? <div class="pb" style="flex:1.25"><GameRowFields /></div> : (
        <div class="pb" style="flex:1.25">
          <div class="ident">
            <h2 data-testid="inspector-name">{pickedName.value}</h2>
            <span class="dim">{about.value}</span>
            <div class="doors"><button class="on">Click</button><button onClick={() => go('flow')}>Flow</button><button onClick={() => go('flow')}>Code</button></div>
          </div>
          <Fields />
        </div>
      )}
      {samples && <AgentFeed />}
    </>
  )
}

/** The mockup's art agent: only with samples on. */
function AgentFeed() {
  let feedEl: HTMLUListElement | undefined, text: HTMLInputElement | undefined
  onMount(() => {
    nodes.feed = feedEl
    return () => { nodes.feed = undefined }
  })
  return (
    <>
      <div class="ph">
        <span class="dot" style="background:var(--ac)"></span><b>Art agent</b><span class="dim">sample</span><span class="sp"></span>
        <Button emphasis="frame" size="sm" class="btn ghost" style="height:18px" onClick={() => { paused.value = !paused.value }}>{paused.value ? 'Resume' : 'Pause'}</Button>
      </div>
      <ul class="pb feed" ref={feedEl} style="flex:1" aria-live="polite">
        {feed.value.map((it) => (
          <li key={it.id}>
            <time>{it.time}</time>
            <div>
              {it.title}
              {it.sub && <small>{it.sub}</small>}
              {waiting.value === it.id && (
                <div class="wait">
                  <Button emphasis="frame" size="sm" tone="accent" class="btn pri" style="height:20px" onClick={() => decide(true)}>Keep</Button>
                  <Button emphasis="frame" size="sm" class="btn" style="height:20px" onClick={() => decide(false)}>Undo</Button>
                </div>
              )}
            </div>
          </li>
        ))}
      </ul>
      <form class="prompt" onSubmit={(e: Event) => { e.preventDefault(); say(text!.value); text!.value = '' }}>
        <input ref={text} aria-label="Talk to the art agent" placeholder="Talk to this agent" />
        <Button emphasis="frame" size="sm" tone="accent" class="btn" type="submit">Send</Button>
      </form>
    </>
  )
}

/** While a game plays inside the editor, Replay is its tape; otherwise the sample timeline. */
export function Replay() {
  return <>{onTape() ? <GameTape /> : samples ? <SampleReplay /> : <p class="note dim3" data-testid="replay-empty">Play the game to record a replay.</p>}</>
}

function SampleReplay() {
  let dragging = false
  const at = (e: PointerEvent) => {
    const r = (e.currentTarget as HTMLElement).getBoundingClientRect()
    scrub((e.clientX - r.left) / r.width)
  }
  return (
    <div class="tlb">
      <div class="lanes"><span>Game</span><span>Agents</span><span>Team</span></div>
      <div
        class="track"
        onPointerDown={(e: PointerEvent) => { dragging = true; (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId); at(e) }}
        onPointerMove={(e: PointerEvent) => { if (dragging) at(e) }}
        onPointerUp={() => { dragging = false }}
        onPointerCancel={() => { dragging = false }}
      >
        <div>
          <span class="ev s" style="left:0;width:44%">Fight over Earth</span>
          <span class="ev s" style="left:44.3%;width:28%">Approach</span>
          <span class="ev s" style="left:72.6%;width:27.4%">Docked</span>
        </div>
        <div>{marks.value.map((m, i) => <span key={i} class="ev a" style={`left:${m}%;width:2px`}></span>)}</div>
        <div>
          <span class="ev t" style="left:18%;width:2px"></span>
          <span class="ev t" style="left:61%;width:2px"></span>
          <span class="ev t" style="left:63%;width:2px"></span>
        </div>
        <i class="ph-line" style={`left:${p.value * 100}%`}></i>
      </div>
    </div>
  )
}
