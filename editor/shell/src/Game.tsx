// The game Play runs inside the editor, in the viewport's place, drawn from the frames it hands over. Keys and clicks go back to it. [private]
import { effect, onMount, state } from 'weft'
import { big, maxOnPlay, play, setMaxOnPlay, toggleBig } from './Play'
import { ipc } from './store'
import { tape } from './Tape'
import { readback } from './Viewport'

// A browser key by where it sits, to SDL's scancode name, which is what a game's buttons name.
const named: Record<string, string> = {
  ArrowLeft: 'Left', ArrowRight: 'Right', ArrowUp: 'Up', ArrowDown: 'Down', Space: 'Space', Enter: 'Return', Tab: 'Tab', Backspace: 'Backspace',
  ShiftLeft: 'Left Shift', ShiftRight: 'Right Shift', ControlLeft: 'Left Ctrl', ControlRight: 'Right Ctrl', AltLeft: 'Left Alt', AltRight: 'Right Alt',
  Comma: 'Comma', Period: 'Period', Slash: 'Slash', Semicolon: 'Semicolon', Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']',
}
const scancode = (code: string) => named[code] ?? (/^Key[A-Z]$/.test(code) ? code.slice(3) : /^Digit\d$/.test(code) ? code.slice(5) : /^F\d+$/.test(code) ? code : '')
const send = (line: string) => ipc.send('play-input', line)
const held = new Set<string>()
/** Lets go of every key, so nothing stays held when the game loses focus. */
const release = () => { for (const n of held) send(`k 0 ${n}`); held.clear() }

// Aspect ratios to try the game at, as in Unity's Game view. Free fills the space.
const aspects = [['Free', 0], ['16:9', 16 / 9], ['16:10', 16 / 10], ['4:3', 4 / 3], ['Phone 19.5:9', 19.5 / 9], ['Phone tall 9:19.5', 9 / 19.5]] as const
const remembered = () => { try { return localStorage.getItem('keel.game.aspect') ?? 'Free' } catch { return 'Free' } }
const aspect = state(remembered())
const fps = state(0)
const shown = state('')
/** A console's own resolution: it's shown at whole-number scales, pixels kept square and sharp. */
let native: [number, number] | null = null

export function Game() {
  let box: HTMLDivElement | undefined, canvas: HTMLCanvasElement | undefined
  /** The biggest box of the chosen aspect that fits, in CSS pixels; the game draws it at device pixels. */
  const size = () => {
    const r = box!.getBoundingClientRect(), d = box!.ownerDocument.defaultView!.devicePixelRatio
    const want = aspects.find(([n]) => n === aspect.value)?.[1] || 0
    let w = r.width, h = r.height - 26
    if (native) {
      const k = Math.max(1, Math.floor(Math.min((w * d) / native[0], (h * d) / native[1])))
      canvas!.style.width = `${(native[0] * k) / d}px`
      canvas!.style.height = `${(native[1] * k) / d}px`
      return
    }
    if (want) { if (w / h > want) w = h * want; else h = w / want }
    if (w < 2 || h < 2) return
    canvas!.style.width = `${Math.round(w)}px`
    canvas!.style.height = `${Math.round(h)}px`
    send(`s ${Math.round(w * d)} ${Math.round(h * d)}`)
  }
  onMount(() => {
    let stop: (() => void) | null = null
    const ro = new ResizeObserver(size)
    ro.observe(box!)
    effect(() => { aspect.value; size() })
    let count = 0
    const every = setInterval(() => { fps.value = count; count = 0 }, 1000)
    effect(() => {
      const p = play.value
      stop?.()
      stop = null
      if (p?.state === 'playing' && (p as any).frames) {
        native = null
        canvas!.style.imageRendering = (p as any).pixel ? 'pixelated' : ''
        stop = readback(canvas!, (p as any).frames, (w, h, head) => {
          count += 1
          if ((p as any).pixel && (native?.[0] !== w || native?.[1] !== h)) { native = [w, h]; size() }
          shown.value = `${w}×${h}`
          if (head[3] !== tape.value.at || head[4] !== tape.value.length) tape.value = { at: head[3], length: head[4] }
        })
        size()
        canvas!.focus()
      }
    })
    return () => { stop?.(); ro.disconnect(); clearInterval(every) }
  })
  // Escape stays the editor's: out of full screen, or away from the game. The game never sees it.
  const key = (down: boolean) => (e: KeyboardEvent) => {
    if (e.code === 'Escape') { if (down && box!.ownerDocument.fullscreenElement) box!.ownerDocument.exitFullscreen(); else if (down) canvas!.blur(); return }
    const name = scancode(e.code)
    if (!name || e.metaKey) return
    e.preventDefault()
    if (e.repeat) return
    if (down) held.add(name)
    else held.delete(name)
    send(`k ${down ? 1 : 0} ${name}`)
  }
  const click = (e: PointerEvent) => {
    canvas!.focus()
    const r = canvas!.getBoundingClientRect()
    send(`c ${((e.clientX - r.left) / r.width).toFixed(4)} ${((e.clientY - r.top) / r.height).toFixed(4)}`)
  }
  const inEditor = () => play.value?.state === 'playing' && !!(play.value as any).frames
  return (
    <div class="game" ref={box} data-testid="game">
      <canvas ref={canvas} class="game-pic" tabIndex={0} data-testid="game-picture" onKeyDown={key(true)} onKeyUp={key(false)} onPointerUp={click} onBlur={release} />
      {!inEditor() && <div class="game-idle">{play.value?.state === 'building' ? 'Building…' : 'Press Play to run the game here'}</div>}
      <div class="game-bar">
        <select hidden={!!(play.value as any)?.pixel} aria-label="Aspect" data-testid="game-aspect" value={aspect.value} onChange={(e: Event) => { aspect.value = (e.currentTarget as HTMLSelectElement).value; try { localStorage.setItem('keel.game.aspect', aspect.value) } catch {} }}>
          {aspects.map(([n]) => <option key={n} value={n}>{n}</option>)}
        </select>
        <span class="sp" />
        {inEditor() && <span class="mono dim3" data-testid="game-stats">{fps.value} fps · {shown.value}</span>}
        <button class={`game-word${maxOnPlay.value ? ' on' : ''}`} title="Fill the window with the game whenever it plays" data-testid="game-max-on-play" aria-pressed={maxOnPlay.value} onClick={() => setMaxOnPlay(!maxOnPlay.value)}>Maximize on Play</button>
        <button title={big.value ? 'Put the layout back' : 'Fill the window with the game'} data-testid="game-max" aria-pressed={big.value} onClick={() => toggleBig()}>{big.value ? '⤡' : '⤢'}</button>
        <button title="Full screen (Esc to leave)" data-testid="game-full" disabled={!inEditor()} onClick={() => box!.requestFullscreen()}>⛶</button>
      </div>
    </div>
  )
}
