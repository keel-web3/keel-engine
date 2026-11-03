// Something small and modal above the panels. Inline when it can be; a child window when it would sit over the native picture. [private]
import { dressWindow, panelBox } from './Dock'
import { live } from './views/scene/model'
import { nodeRequire } from './store'

const hidden = nodeRequire('node:process').env.KEEL_E0_HIDE === '1'

type Mount = (host: HTMLElement, close: () => void) => (() => void) | void
let closeOpen: (() => void) | null = null
let made = 0 // a closing window still answers to its name, so each gets a new one

/** `top` is from the main window's top edge, and `left` from its left edge, or centred without one. Only one shows at a time. */
export function popover(w: number, h: number, top: number, mount: Mount, left?: number) {
  closeOpen?.()
  const x = Math.round(left ?? (window.innerWidth - w) / 2)
  const pic = live.value ? panelBox('Viewport') : null
  const over = !!pic && x < pic.x + pic.w && x + w > pic.x && top < pic.y + pic.h && top + h > pic.y
  const focused = document.activeElement as HTMLElement | null
  let host: HTMLElement, leave: () => void, stop: (() => void) | void, done = false

  const close = () => {
    if (done) return
    done = true
    closeOpen = null
    stop?.()
    leave()
    focused?.focus?.()
  }

  if (over) {
    const win = window.open('about:blank', `popover${++made}`, `popup,width=${w},height=${h},left=${window.screenX + x},top=${window.screenY + top}`)!
    dressWindow(win)
    win.document.body.classList.add('in-popover')
    host = win.document.createElement('div')
    host.className = 'pop-window'
    win.document.body.append(host)
    if (!hidden) win.addEventListener('blur', close)
    win.addEventListener('pagehide', close)
    leave = () => win.close()
    win.focus()
  } else {
    const back = document.createElement('div')
    back.className = 'pop-back'
    host = document.createElement('div')
    host.className = 'pop-box'
    host.style.cssText = left === undefined ? `width:${w}px;margin-top:${top}px` : `width:${w}px;position:absolute;top:${top}px;left:${x}px`
    back.append(host)
    back.addEventListener('pointerdown', (e) => { if (e.target === back) close() })
    document.body.append(back)
    leave = () => back.remove()
  }
  closeOpen = close
  stop = mount(host, close)
  return close
}
