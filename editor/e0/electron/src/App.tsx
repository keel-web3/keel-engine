import { DockHost } from './Dock'
import { Graph } from './Graph'
import { Inspector } from './Inspector'
import { status } from './store'
import { Timeline } from './Timeline'
import { Tree } from './Tree'
import { Viewport } from './Viewport'

const panels = [
  { name: 'Viewport', view: () => <Viewport /> },
  { name: 'Scene', view: () => <Tree /> },
  { name: 'Timeline', view: () => <Timeline /> },
  { name: 'Graph', view: () => <Graph /> },
  { name: 'Inspector', view: () => <Inspector /> },
]

export function Dock() {
  return (
    <div class="app">
      <DockHost views={panels} />
      <div class="status mono">{status.value}</div>
    </div>
  )
}
