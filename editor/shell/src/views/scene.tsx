import { Console, ConsoleHead } from '../Console'
import type { Panel } from '../Dock'
import { Viewport } from '../Viewport'
import { Inspector, InspectorHead, Replay, ReplayHead, SceneHead, SceneTree } from './scene/panes'
import { ShapesPanel } from './scene/shapes'
import './scene/scene.css'

export const panels: Panel[] = [
  { name: 'Scene', view: () => <SceneTree />, head: () => <SceneHead /> },
  { name: 'Viewport', view: () => <Viewport /> },
  { name: 'Inspector', view: () => <Inspector />, head: () => <InspectorHead /> },
  { name: 'Replay', view: () => <Replay />, head: () => <ReplayHead /> },
  { name: 'Console', view: () => <Console />, head: () => <ConsoleHead /> },
  { name: 'Shapes', view: () => <ShapesPanel /> },
]
