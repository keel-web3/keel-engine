// The starting dock layout of each view, with the mockup's proportions. [private]
import { pane, type Node } from './Dock'

const row = (kids: Node[], grow: number[]): Node => ({ kind: 'split', dir: 'row', kids, grow })
const col = (kids: Node[], grow: number[]): Node => ({ kind: 'split', dir: 'col', kids, grow })

export const layouts = (): Record<string, Node> => ({
  scene: row([pane('s-left', ['Scene', 'Shapes']), col([pane('s-view', ['Viewport']), pane('s-replay', ['Replay', 'Console', 'Data'])], [0.86, 0.14]), pane('s-right', ['Inspector'])], [0.16, 0.64, 0.2]),
  flow: row([pane('f-flow', ['Flow']), pane('f-code', ['Code'])], [0.72, 0.28]),
  recipe: row([pane('r-parts', ['Parts']), pane('r-model', ['Model']), pane('r-object', ['This object'])], [0.14, 0.66, 0.2]),
  targets: row([pane('t-grid', ['Targets']), pane('t-setup', ['Setup', 'Pipelines', 'Support', 'Compare']), pane('t-rules', ['Machine art', 'Source', 'What survives'])], [0.26, 0.42, 0.32]),
  tests: row([pane('e-ladder', ['Test ladder']), pane('e-run', ['Run']), pane('e-why', ['Why it failed'])], [0.16, 0.63, 0.21]),
  agents: row([pane('a-roster', ['Agents']), pane('a-work', ['Work']), pane('a-allowed', ['Allowed'])], [0.15, 0.66, 0.19]),
  team: row([pane('m-shared', ['Shared view']), col([pane('m-check', ['Checkpoints']), pane('m-mem', ['Memory']), pane('m-bridge', ['Bridge'])], [0.45, 0.35, 0.2])], [0.76, 0.24]),
  plan: pane('p-plan', ['Plan']),
  work: row([pane('w-branches', ['Sprints']), pane('w-branch', ['Branch', 'Stills'])], [0.38, 0.62]),
})
