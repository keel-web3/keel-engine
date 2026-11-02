import type { Panel } from '../Dock'
import { Game } from '../Game'
import { Viewport } from '../Viewport'
import { Inspector, InspectorHead, Replay, ReplayHead, SceneHead, SceneTree } from './scene/panes'
import './scene/scene.css'

export const panels: Panel[] = [
  { name: 'Scene', view: () => <SceneTree />, head: () => <SceneHead /> },
  { name: 'Viewport', view: () => <Viewport /> },
  { name: 'Game', view: () => <Game /> },
  { name: 'Inspector', view: () => <Inspector />, head: () => <InspectorHead /> },
  { name: 'Replay', view: () => <Replay />, head: () => <ReplayHead /> },
]
