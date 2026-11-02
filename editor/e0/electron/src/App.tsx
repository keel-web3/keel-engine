import { Pane, sizes, Splitter } from './Dock'
import { Graph } from './Graph'
import { Inspector } from './Inspector'
import { status } from './store'
import { Timeline } from './Timeline'
import { Tree } from './Tree'
import { Viewport } from './Viewport'

const panels = [
  { name: 'Scene', view: () => <Tree /> },
  { name: 'Timeline', view: () => <Timeline /> },
  { name: 'Graph', view: () => <Graph /> },
  { name: 'Inspector', view: () => <Inspector /> },
]

export function Dock() {
  return (
    <div class="app">
      <div hidden>{panels.map((p) => <div key={p.name} class="fill col" data-panel={p.name}>{p.view()}</div>)}</div>
      <div class="dock" style={{ 'grid-template-columns': `${sizes.value.left}px 1px minmax(0,1fr) 1px ${sizes.value.right}px`, 'grid-template-rows': `minmax(0,1fr) 1px ${sizes.value.bottom}px` }}>
        <div class="c1"><Pane slot="left" /></div>
        <div class="s1"><Splitter axis="x" size="left" sign={1} /></div>
        <div class="c2"><Viewport /></div>
        <div class="s2"><Splitter axis="y" size="bottom" sign={-1} /></div>
        <div class="c3"><Pane slot="bottom" /></div>
        <div class="s3"><Splitter axis="x" size="right" sign={-1} /></div>
        <div class="c4"><Pane slot="right" /></div>
      </div>
      <div class="status mono">{status.value}</div>
    </div>
  )
}
