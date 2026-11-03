import { derived } from 'weft'
import { treeRow, treeRows } from '../../shared/fixture.mjs'
import { selected } from './store'
import { VirtualList } from './VirtualList'

function Row({ i }: { i: () => number }) {
  const r = derived(() => treeRow(i()))
  return (
    <button class="row" role="treeitem" style={{ 'padding-left': `${8 + r.value.depth * 12}px` }} aria-selected={r.value.id !== null && r.value.id === selected.value} onClick={() => { if (r.value.id) selected.value = r.value.id }}>
      <span class="t">{r.value.name}</span>
      <span class="n">{i()}</span>
    </button>
  )
}

export function Tree() {
  return <VirtualList label="Scene tree" count={treeRows} rowHeight={22} row={(i) => <Row i={i} />} />
}
