import { derived, onMount, state } from 'weft'

/** Rows at a fixed height. Only the ones in view exist, so 100,000 rows cost the same as 30. */
export function VirtualList({ count, rowHeight, row, label }: { count: number; rowHeight: number; row: (i: () => number) => any; label: string }) {
  const top = state(0)
  const height = state(400)
  let el: HTMLDivElement | undefined
  const slots = derived(() => Array.from({ length: Math.min(count, Math.ceil(height.value / rowHeight) + 5) }, (_, n) => n))
  const first = derived(() => Math.min(count - slots.value.length, Math.max(0, Math.floor(top.value / rowHeight) - 2)))
  onMount(() => {
    const ro = new ResizeObserver(() => { height.value = el!.clientHeight })
    ro.observe(el!)
    return () => ro.disconnect()
  })
  return (
    <div class="pb vlist" ref={el} role="tree" aria-label={label} tabindex="0" data-testid={label} onScroll={() => { top.value = el!.scrollTop }}>
      <div style={{ height: `${count * rowHeight}px`, position: 'relative' }}>
        {slots.value.map((n) => <Slot key={n} n={n} first={first} rowHeight={rowHeight} row={row} />)}
      </div>
    </div>
  )
}

function Slot({ n, first, rowHeight, row }: any) {
  const i = derived(() => first.value + n)
  return <div class="vslot" style={{ transform: `translateY(${i.value * rowHeight}px)`, height: `${rowHeight}px` }}>{row(() => i.value)}</div>
}
