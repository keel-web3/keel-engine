// Weft listens for delegated events on the main document only, so a window opened on this page would never hear them. [private]
// This does the same walk for such a window. Reported upstream as a Weft gap; this goes when Weft handles other documents.
const names = ['click', 'dblclick', 'contextmenu', 'input', 'change', 'keydown', 'keyup', 'pointerdown', 'pointermove', 'pointerup', 'pointercancel', 'mousedown', 'mouseup', 'mousemove', 'focusin', 'focusout', 'touchstart', 'touchend', 'touchmove', 'dragstart', 'dragover', 'drop', 'beforeinput', 'wheel']

function dispatch(e: Event) {
  const key = `_$$${e.type}`
  let node = e.target as any
  Object.defineProperty(e, 'currentTarget', { configurable: true, get: () => node || (e.target as Node).ownerDocument })
  while (node) {
    const handler = node[key]
    if (handler && !node.disabled) {
      const data = node[`${key}Data`]
      data !== undefined ? handler.call(node, data, e) : handler.call(node, e)
      if (e.cancelBubble) return
    }
    node = node.parentNode
  }
}

export function delegateIn(doc: Document) {
  for (const name of names) doc.addEventListener(name, dispatch)
}
