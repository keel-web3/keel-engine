/** A canvas that fills its box at device scale. Heavy panels draw here, not in the DOM. */
export function fit(c: HTMLCanvasElement) {
  const dpr = window.devicePixelRatio || 1
  const w = c.clientWidth, h = c.clientHeight
  if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr) }
  const g = c.getContext('2d', { alpha: false })!
  g.setTransform(dpr, 0, 0, dpr, 0, 0)
  return { g, w, h }
}
