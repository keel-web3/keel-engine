// Which view is showing, and how views and panels link to each other. [private]
import { derived, state } from 'weft'

export const views = ['scene', 'flow', 'recipe', 'targets', 'tests', 'agents', 'team', 'plan', 'work'] as const
export type View = (typeof views)[number]
export const view = state<View>('scene')
/** Developer mode shows the views about building KEEL itself. Off, a user sees only their own game. */
export const developer = state(false)
const forDevelopers: View[] = ['agents', 'team', 'plan', 'work']
export const shownViews = derived(() => views.filter((v) => developer.value || !forDevelopers.includes(v)))
export const go = (v: View) => { if (shownViews.value.includes(v)) view.value = v }

/** An image from public/images. Absolute, because floating windows have no base address of their own. */
export const image = (name: string) => new URL(`images/${name}`, location.href).href
