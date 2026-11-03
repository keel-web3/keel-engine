import { derived, effect, onMount, state } from 'weft'
import { on } from 'weft/browser'
import { Button } from '@weft/warp'
import { go, image } from './nav'
import { ipc, lightMode, nodeRequire, overlay, replay, setOverlay, status, viewMode } from './store'
import { core, objects } from './core'
import { STRIP, c1, c2, frame, heat, hudMode, lastPick, live, picked, pickedName, rows, say, viewportBox } from './views/scene/model'
import { tip } from './actions'
import './views/scene/scene.css'
import { Game } from './Game'
import { play } from './Play'
import { samples } from './samples'

/** While the game plays inside the editor it takes the viewport's place. Scene peeks back at the editor's view. */
export const scenePeek = state(false)
const gameOn = derived(() => play.value?.state === 'playing' && !!play.value.frames)
const showingGame = derived(() => gameOn.value && !scenePeek.value)
/** A game with no scene of its own shows a poster, not an empty picture. */
const posterUp = () => !samples && !!core.value.project && !gameOn.value && rows.value.length === 0

const OFF = { x: -10, y: -10, w: 2, h: 2 }
const modes = ['Lit', 'Wire', 'Heat', 'Parts'] as const
const frames = [['fight', 'native-fight.jpg', "The player's ship flying over Earth, a real KEEL frame"], ['station', 'native-station.jpg', 'The ship approaching the station'], ['dock', 'native-dock.jpg', 'The station market screen']] as const
const parts = [['Engine pod', 39.5, 60, 7, 12.4], ['Engine pod', 53.5, 60, 7, 12.4], ['Hull', 33, 52.5, 34, 7.5], ['Fins', 47.5, 74, 5, 12]] as const

/** Draws readback frames. The surface and child paths show nothing here: the native picture sits over this box. */
export function readback(c: HTMLCanvasElement, file: string, onFrame?: (w: number, h: number, head: Uint32Array) => void) {
  const fs = nodeRequire('node:fs')
  const fd = fs.openSync(file, 'r')
  const head = new Uint32Array(16)
  let seen = 0, id = 0, pixels: Uint8Array | null = null, image: ImageData | null = null
  const g = c.getContext('2d', { alpha: false })!
  const tick = () => {
    fs.readSync(fd, new Uint8Array(head.buffer), 0, 64, 0)
    if (head[0] !== seen && head[1]) {
      seen = head[0]
      const w = head[1], h = head[2]
      if (!pixels || image!.width !== w || image!.height !== h) { pixels = new Uint8Array(w * h * 4); image = new ImageData(w, h); c.width = w; c.height = h }
      fs.readSync(fd, pixels, 0, pixels.length, 64)
      const d = image!.data
      for (let i = 0; i < pixels.length; i += 4) { d[i] = pixels[i + 2]; d[i + 1] = pixels[i + 1]; d[i + 2] = pixels[i]; d[i + 3] = 255 }
      g.putImageData(image!, 0, 0)
      onFrame?.(w, h, head)
    }
    id = requestAnimationFrame(tick)
  }
  id = requestAnimationFrame(tick)
  return () => { cancelAnimationFrame(id); fs.closeSync(fd) }
}

/** Where a cursor sits on the picture: a fraction of the frame, which is cover-fit like the pictures. */
const onFrame = (x: number, y: number) =>
  `transform:translate(calc(50cqw + ${x - 0.5} * max(100cqw, 177.78cqh)), calc(50cqh + ${y - 0.5} * max(100cqw, 177.78cqh) * .5625))`

export function Viewport() {
  const overlayTip = tip('scene.overlay')
  let box: HTMLDivElement | undefined, pick: HTMLButtonElement | undefined, canvas: HTMLCanvasElement | undefined, ask: HTMLInputElement | undefined
  const readbackOn = state(false)
  let stop: (() => void) | null = null
  const sendRect = () => {
    const r = box!.getBoundingClientRect()
    // Sample mode, or behind another tab: parked out of sight, since the native picture sits above everything.
    if (!live.value || showingGame.value || !core.value.project || posterUp() || !r.width || !r.height) ipc.send('vp-rect', OFF)
    else ipc.send('vp-rect', { x: r.left, y: r.top + STRIP, w: r.width, h: Math.max(2, r.height - STRIP) })
  }
  onMount(() => {
    viewportBox.el = box
    const ro = new ResizeObserver(sendRect)
    ro.observe(box!)
    // The dock can move this box without changing its size.
    on(window, 'dock-moved' as any, sendRect)
    effect(() => { live.value; showingGame.value; core.value.project; posterUp(); sendRect() })
    effect(() => { if (!gameOn.value) scenePeek.value = false })
    sendRect()
    let linked = false
    const sendScene = () => ipc.invoke('vp-scene', objects.value).then((r: any) => { if (r?.error) status.value = r.error })
    effect(() => { objects.value; if (linked) sendScene() })
    effect(() => { ipc.send('vp-send', { cmd: 'object.select', id: lastPick.value?.hit ? lastPick.value.id : (objects.value[picked.value]?.art || objects.value[picked.value]?.shape) && !objects.value[picked.value]?.places ? picked.value : '' }) })
    const onPick = (_e: unknown, m: any) => {
      lastPick.value = m
      if (m.hit) picked.value = m.id.replace(/\[\d+\]$/, '')
    }
    ipc.on('vp-pick', onPick)
    const connected = (_e: unknown, m: { mode: string; reconnectMs: number; shm: string | null }) => {
      linked = true
      replay()
      ipc.send('vp-send', { cmd: 'view.mode', mode: viewMode.value })
      ipc.send('vp-send', { cmd: 'light.mode', mode: lightMode.value })
      sendScene()
      sendRect()
      status.value = m.reconnectMs ? `Viewport back in ${m.reconnectMs} ms` : `Viewport: ${m.mode}`
      ;(window as any).__lastReconnect = m.reconnectMs
      if (m.shm) {
        readbackOn.value = true
        stop?.()
        setTimeout(() => { stop = readback(canvas!, m.shm!) }, 100)
      }
    }
    ipc.on('vp-connected', connected)
    // It may have connected before this panel existed.
    ipc.invoke('vp-state').then((m: any) => { if (m) connected(null, m) })
    ipc.on('popup-pick', (_e: unknown, v: string) => { viewMode.value = v })
    effect(() => { ipc.send('vp-send', { cmd: 'view.mode', mode: viewMode.value }) })
    effect(() => { ipc.send('vp-send', { cmd: 'light.mode', mode: lightMode.value }) })
    return () => { ipc.off('vp-connected', connected); ipc.off('vp-pick', onPick) }
  })
  // Readback only: the other paths take the mouse in their native view, before it reaches this page.
  const mouse = (kind: number) => (e: PointerEvent) => {
    if (kind === 2 && !e.buttons) return
    const r = canvas!.getBoundingClientRect()
    if (kind === 1) canvas!.setPointerCapture(e.pointerId)
    ipc.send('vp-send', { cmd: 'input.send', kind, x: (e.clientX - r.left) / r.width, y: (e.clientY - r.top) / r.height })
  }
  const wheel = (e: WheelEvent) => ipc.send('vp-send', { cmd: 'input.send', kind: 4, x: 0, y: e.deltaY })
  const openMenu = () => {
    const r = pick!.getBoundingClientRect()
    ipc.send('popup-open', { x: r.left, y: r.bottom + 2 })
  }
  const choose = (m: (typeof modes)[number]) => {
    hudMode.value = m
    if (m !== 'Heat') viewMode.value = m === 'Lit' ? 'lit' : m === 'Wire' ? 'wire' : 'parts'
  }
  const submit = (e: Event) => {
    e.preventDefault()
    say(ask!.value || 'Change this ship')
    ask!.value = ''
  }
  return (
    <div class="vp fill" ref={box} data-testid="Viewport">
      <div class="strip" hidden={!live.value}></div>
      <canvas ref={canvas} class="live-canvas" hidden={!(live.value && readbackOn.value)} onPointerDown={mouse(1)} onPointerMove={mouse(2)} onPointerUp={mouse(3)} onWheel={wheel} />
      {samples && (
        <>
          <div class={hudMode.value === 'Wire' ? 'fr wire' : hudMode.value === 'Heat' ? 'fr heatm' : 'fr'} style={`--h:${((heat.value - 0.5) * 1.4).toFixed(2)}`} hidden={live.value}>
            {frames.map(([f, file, alt]) => <img key={f} class={frame.value === f ? 'on' : ''} src={image(file)} alt={alt} />)}
            <div hidden={frame.value === 'dock'}>
              <div class="heat" style="left:39.5%;top:60%;width:7%;height:12.4%"></div>
              <div class="heat" style="left:53.5%;top:60%;width:7%;height:12.4%"></div>
              <div class="heat" style="left:47.5%;top:74%;width:5%;height:12%"></div>
              <div class="sel" hidden={picked.value !== 'ship'}><span class="tag">Player ship · Interceptor</span></div>
              <span class="mk" style="left:50.5%;top:40%">Station · 645 m</span>
              <span class="mk" style="left:14.5%;top:50%">Pirate 2 · patrol</span>
              <div hidden={hudMode.value !== 'Parts'}>
                {parts.map(([t, x, y, w, h], i) => <div key={i} class="pt" style={`left:${x}%;top:${y}%;width:${w}%;height:${h}%`}><span class="tag">{t}</span></div>)}
              </div>
            </div>
          </div>
          <div class="cur" hidden={live.value} style={onFrame(c1.value.x, c1.value.y)}>
            <svg width="14" height="16" viewBox="0 0 14 16"><path d="M1 1l11 7-5 1.3L4.6 15z" fill="var(--ac)" stroke="#000" stroke-width=".7" /></svg>
            <span style="background:var(--ac);color:var(--onac)">Art agent</span>
          </div>
          <div class="cur" hidden={live.value} style={`transform:translate(${c2.value.x}cqw,${c2.value.y}cqh);transition-duration:2.6s`}>
            <svg width="14" height="16" viewBox="0 0 14 16"><path d="M1 1l11 7-5 1.3L4.6 15z" fill="var(--tm)" stroke="#000" stroke-width=".7" /></svg>
            <span style="background:var(--tm);color:#0c0d10">Rae</span>
          </div>
        </>
      )}
      <div class="hud">
        {modes.map((m) => <button key={m} aria-pressed={hudMode.value === m ? 'true' : 'false'} onClick={() => choose(m)}>{m}</button>)}
        <button aria-pressed={live.value ? 'true' : 'false'} data-testid="live" onClick={() => { live.value = !live.value }}>Live</button>
      </div>
      <div class="tools" hidden={!live.value}>
        <button class="drop" ref={pick} data-testid="view-mode" onClick={openMenu}>{viewMode.value} ▾</button>
        <Button emphasis="frame" size="sm" data-testid="overlay" title={overlayTip} aria-pressed={overlay.value} onClick={() => setOverlay(!overlay.value)}>Overlay</Button>
        <Button emphasis="frame" size="sm" data-testid="light" title="Editor light: a floor and a steady light to work by. Game light: what the game's own lighting draws." onClick={() => { lightMode.value = lightMode.value === 'editor' ? 'game' : 'editor' }}>{lightMode.value === 'editor' ? 'Light: Editor' : 'Light: Game'}</Button>
      </div>
      {showingGame.value && <Game />}
      {posterUp() && <Poster />}
      {gameOn.value && <div class="game-swap" role="tablist"><button role="tab" aria-selected={scenePeek.value} data-testid="show-scene" onClick={() => { scenePeek.value = true }}>Scene</button><button role="tab" aria-selected={!scenePeek.value} data-testid="show-game" onClick={() => { scenePeek.value = false }}>Game</button></div>}
      <div class="stat">
        {live.value ? <><b>{lastPick.value?.hit ? lastPick.value.path : 'Live'}</b><br />{lastPick.value ? `Picked in ${lastPick.value.ms.toFixed(1)} ms` : 'Click a part'}</> : samples ? <><b>120 fps</b> · 8.1 ms<br />Sample · hot patch 42 ms</> : <b>Live is off</b>}
      </div>
      {samples && (
        <div class="ask" hidden={live.value}>
          <form onSubmit={submit}>
            <span class="ac mono">✦</span>
            <input ref={ask} aria-label="Ask about the selected ship" placeholder="Change this ship…" />
            <span class="mono dim3">{pickedName.value}</span>
            <Button emphasis="frame" size="sm" class="btn" type="submit">Ask</Button>
          </form>
          <div class="chips">
            {['Hotter engines', 'Slimmer wings', 'Show me 8 options', 'Open the recipe'].map((a) => (
              <button key={a} class="chip" type="button" onClick={() => (a === 'Open the recipe' ? go('recipe') : say(a))}>{a}</button>
            ))}
          </div>
        </div>
      )}
    </div>
  )
}

/** A game with no scene: what it is, and a way to see it play, here in the viewport. */
const poster = state('')
function Poster() {
  const run = async (how: 'play-watch' | 'play-live') => {
    poster.value = ''
    const r = await ipc.invoke(how)
    if (r?.error) poster.value = r.error
  }
  return (
    <div class="vp-poster" data-testid="vp-poster">
      <b>{core.value.title || core.value.name}</b>
      {play.value?.state === 'building'
        ? <span data-testid="vp-building">Building it to play here…</span>
        : (
          <>
            <span>Watch the game's own replay, or play it, here.</span>
            <div class="acts">
              <Button emphasis="frame" size="sm" tone="accent" class="btn pri" data-testid="vp-watch" onClick={() => run('play-watch')}>Watch its replay</Button>
              <Button emphasis="frame" size="sm" class="btn" data-testid="vp-play" onClick={() => run('play-live')}>Play here</Button>
            </div>
          </>
        )}
      {(poster.value || (play.value?.state === 'failed' && play.value.message)) && <span class="ma-ask" data-testid="vp-problem">{poster.value || play.value?.message}</span>}
    </div>
  )
}
