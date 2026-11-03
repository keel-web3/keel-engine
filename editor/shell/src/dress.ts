// Gives every .btn Warp's frame and sweep, as the mockup does. Watches for new buttons, in any window. [private]
import { installSweep } from '@weft/ui-core'

const corners = '<i></i><i></i><i></i><i></i>'
const frame = `<span data-part="frame-corners" aria-hidden="true">${corners}</span><span data-part="sweep-corners" aria-hidden="true">${corners}</span><span data-part="sweep-outline" aria-hidden="true"><i></i><i></i><i></i><i></i><i></i><i></i></span>`

function dressButton(b: HTMLElement) {
  b.dataset.scope = 'button'
  b.dataset.emphasis = 'frame'
  b.dataset.tone = b.classList.contains('pri') ? 'accent' : 'neutral'
  b.dataset.sweep = ''
  const doc = b.ownerDocument
  const label = doc.createElement('span')
  label.dataset.part = 'sweep-label'
  label.append(...Array.from(b.childNodes))
  const copy = label.cloneNode(true) as HTMLElement
  copy.dataset.part = 'sweep-content'
  copy.setAttribute('aria-hidden', 'true')
  b.insertAdjacentHTML('afterbegin', frame)
  b.append(label, copy)
}

export function dress(doc: Document) {
  const sweep = installSweep(doc)
  const run = (root: ParentNode) => {
    root.querySelectorAll<HTMLElement>('.btn:not([data-scope])').forEach(dressButton)
    sweep.init(root)
  }
  run(doc.body)
  new MutationObserver((list) => {
    for (const m of list) {
      for (const n of Array.from(m.addedNodes)) if (n.nodeType === 1) run(n.parentNode as ParentNode)
      // A label that changes keeps its sweep copy in step.
      const label = (m.target.nodeType === 1 ? m.target as Element : m.target.parentElement)?.closest<HTMLElement>('[data-part=sweep-label]')
      const copy = label?.parentElement?.querySelector('[data-part=sweep-content]')
      if (label && copy && copy.textContent !== label.textContent) copy.textContent = label.textContent
    }
  }).observe(doc.body, { childList: true, subtree: true, characterData: true })
}
