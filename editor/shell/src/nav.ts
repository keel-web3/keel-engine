// Which view is showing, and how views and panels link to each other. [private]
import { state } from 'weft'

export const views = ['scene', 'flow', 'recipe', 'targets', 'tests', 'agents', 'team', 'plan'] as const
export type View = (typeof views)[number]
export const view = state<View>('scene')
export const go = (v: View) => { view.value = v }

/** An image from public/images. Absolute, because floating windows have no base address of their own. */
export const image = (name: string) => new URL(`images/${name}`, location.href).href
