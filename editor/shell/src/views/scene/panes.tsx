import { onMount } from 'weft'
import { interval } from 'weft/browser'
import { Button } from '@weft/warp'
import { go, image } from '../../nav'
import { decide, feed, heat, heatBy, marks, nodes, paused, picked, p, frame, runLoop, say, scrub, situations, speed, timecode, treeRows, waiting } from './model'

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

export function SceneTree() {
  return (
    <>
      <div class="pb" style="flex:1.1">
        {treeRows.map((r, i) => (
          <button key={r.t} class="row" aria-selected={picked.value === i ? 'true' : 'false'} onClick={() => { picked.value = i }}>
            <Glyph g={r.g} />
            <span class="t">{r.t}</span>
            {r.d && <span class="dot" style={`background:${r.d}`}></span>}
            <span class="n">{r.n}</span>
          </button>
        ))}
      </div>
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
  return <span class="mono dim3">{treeRows.length}</span>
}

export function InspectorHead() {
  return <span class="mono dim3">Ship</span>
}

export function ReplayHead() {
  return (
    <>
      <span class="mono dim">{timecode.value}</span>
      <span class="dim3">drag to scrub</span>
    </>
  )
}

export function Inspector() {
  let feedEl: HTMLUListElement | undefined, heatBox: HTMLDivElement | undefined, text: HTMLInputElement | undefined
  onMount(() => {
    nodes.feed = feedEl
    nodes.heat = heatBox
    runLoop(interval)
    return () => { nodes.feed = undefined; nodes.heat = undefined }
  })
  const heatNow = () => heat.value
  return (
    <>
      <div class="pb" style="flex:1.25">
        <div class="ident">
          <h2>Player ship</h2>
          <span class="dim">kind <span class="mono">Ship</span> · tier <span class="mono ac">core</span> · must survive every target</span>
          <div class="doors"><button class="on">Click</button><button onClick={() => go('flow')}>Flow</button><button onClick={() => go('flow')}>Code</button></div>
        </div>
        <div class="sec"><span>Live</span><span>replay</span></div>
        <div>
          <div class="f"><span class="l">Speed</span><span class="v"><span class="val">{speed.value} m/s</span></span><span class="st live">live</span></div>
          <div class="f"><span class="l">Altitude</span><span class="v"><span class="val">902 km</span></span><span class="st live">live</span></div>
          <div class="f"><span class="l">Shield</span><span class="v"><span class="rail"><i style="width:100%"></i></span><span class="val">100%</span></span><span class="st live">live</span></div>
          <div class="f"><span class="l">Hull</span><span class="v"><span class="rail"><i style="width:100%"></i></span><span class="val">100%</span></span><span class="st live">live</span></div>
        </div>
        <div class="sec"><span>Tuning</span></div>
        <div>
          <div ref={heatBox}>
            <div class={heatBy.value ? 'f ag' : 'f'}>
              <span class="l">Engine heat</span>
              <span class="v"><span class="rail"><i style={`width:${heatNow() * 100}%`}></i></span><span class="val">{heat.value.toFixed(2)}</span></span>
              <span class={heatBy.value ? 'st agent' : 'st seed'}>{heatBy.value ? 'agent' : 'seeded'}</span>
            </div>
          </div>
          <div class="f"><span class="l">Thrust floor</span><span class="v"><span class="rail"><i style="width:25%"></i></span><span class="val">0.25</span></span><span class="st pin">pinned</span></div>
          <div class="f"><span class="l">Speed cap</span><span class="v"><span class="rail"><i style="width:60%"></i></span><span class="val">600</span></span><span class="st edit">edited</span></div>
        </div>
        <div class="sec"><span>Art</span></div>
        <div>
          <div class="f"><span class="l">Recipe</span><span class="v"><span class="val">ship_art</span></span><span class="st seed">seeded</span></div>
          <div class="f"><span class="l">Seed</span><span class="v"><span class="val">0x3A91</span></span><span class="st pin">pinned</span></div>
          <div class="f"><span class="l">Role</span><span class="v"><span class="val">Interceptor</span></span><span class="st seed">seeded</span></div>
          <div class="f"><span class="l">Hull texture</span><span class="v"><span class="val">38 KB</span></span><span class="st burn">saved</span></div>
        </div>
      </div>
      <div class="ph">
        <span class="dot" style="background:var(--ac)"></span><b>Art agent</b><span class="dim">working</span><span class="sp"></span>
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

export function Replay() {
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
