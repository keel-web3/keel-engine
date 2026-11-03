import { onMount, state } from 'weft'
import { on } from 'weft/browser'
import { Button } from '@weft/warp'
import { ipc, nodeRequire, overlay, replay, setOverlay, status, viewMode } from './store'

/** Draws readback frames. The surface and child paths show nothing here: the native picture sits over this box. */
function readback(c: HTMLCanvasElement, file: string) {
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
      if (!pixels) { pixels = new Uint8Array(w * h * 4); image = new ImageData(w, h); c.width = w; c.height = h }
      fs.readSync(fd, pixels, 0, pixels.length, 64)
      const d = image!.data
      for (let i = 0; i < pixels.length; i += 4) { d[i] = pixels[i + 2]; d[i + 1] = pixels[i + 1]; d[i + 2] = pixels[i]; d[i + 3] = 255 }
      g.putImageData(image!, 0, 0)
    }
    id = requestAnimationFrame(tick)
  }
  id = requestAnimationFrame(tick)
  return () => { cancelAnimationFrame(id); fs.closeSync(fd) }
}

export function Viewport() {
  let box: HTMLDivElement | undefined, pick: HTMLButtonElement | undefined, canvas: HTMLCanvasElement | undefined
  const readbackOn = state(false)
  let stop: (() => void) | null = null
  const sendRect = () => {
    const r = box!.getBoundingClientRect()
    // Behind another tab: parked out of sight, since the native picture sits above everything.
    if (!r.width || !r.height) ipc.send('vp-rect', { x: -10, y: -10, w: 2, h: 2 })
    else ipc.send('vp-rect', { x: r.left, y: r.top, w: r.width, h: r.height })
  }
  onMount(() => {
    const ro = new ResizeObserver(sendRect)
    ro.observe(box!)
    // The dock can move this box without changing its size.
    on(window, 'dock-moved' as any, sendRect)
    sendRect()
    const connected = (_e: unknown, m: { mode: string; reconnectMs: number; shm: string | null }) => {
      replay()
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
    return () => ipc.off('vp-connected', connected)
  })
  const openMenu = () => {
    const r = pick!.getBoundingClientRect()
    ipc.send('popup-open', { x: r.left, y: r.bottom + 2 })
  }
  return (
    <div class="fill col">
      <div class="ph">
        <button class="drop" ref={pick} data-testid="view-mode" onClick={openMenu}>{viewMode.value} ▾</button>
        <Button emphasis="frame" size="sm" data-testid="overlay" aria-pressed={overlay.value} onClick={() => setOverlay(!overlay.value)}>Overlay</Button>
      </div>
      <div class="vp fill" ref={box} data-testid="Viewport" onPointerDown={() => ipc.send('vp-send', { cmd: 'input.click' })}>
        <canvas ref={canvas} class="fill" hidden={!readbackOn.value} />
      </div>
    </div>
  )
}
