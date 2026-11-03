// One palette reaches every command, view, panel and scene object, and shows the shortcut. [private]
import { derived, onMount, state } from 'weft'
import { render } from 'weft/dom'
import { actions, keysOf, labelOf, runAction, showKey, workspaceActions } from './actions'
import { objects } from './core'
import { revealPanel } from './Dock'
import { go } from './nav'
import { panelNames } from './panels'
import { popover } from './popover'
import { picked } from './views/scene/model'

type Item = { key: string; kind: string; label: string; keys: string; run: () => void }

function everything(): Item[] {
  const named = [...actions, ...workspaceActions()].map((a): Item => ({
    key: a.id, kind: a.view ? 'View' : 'Command', label: labelOf(a), keys: keysOf(a)[0] ? showKey(keysOf(a)[0]) : '', run: () => runAction(a.id),
  }))
  const panels = panelNames().map((name): Item => ({ key: `panel:${name}`, kind: 'Panel', label: name, keys: '', run: () => revealPanel(name) }))
  const things = Object.entries(objects.value).map(([id, o]): Item => ({
    key: `object:${id}`, kind: 'Object', label: String(o?.name ?? id), keys: '', run: () => { picked.value = id; go('scene') },
  }))
  return [...named, ...panels, ...things].filter((i) => i.key !== 'palette')
}

/** Lower is better. Null means no match. Whole words beat letters in order. */
function score(label: string, query: string) {
  const l = label.toLowerCase(), at = l.indexOf(query)
  if (at >= 0) return at
  let i = 0
  for (const c of l) if (c === query[i]) i++
  return i === query.length ? 100 + l.length : null
}

export function search(query: string) {
  const q = query.trim().toLowerCase(), all = everything()
  if (!q) return all
  return all.map((item) => ({ item, s: score(item.label, q) })).filter((e) => e.s !== null).sort((a, b) => a.s! - b.s!).map((e) => e.item)
}

function Palette({ close }: { close: () => void }) {
  let box: HTMLInputElement | undefined, list: HTMLUListElement | undefined
  const query = state('')
  const at = state(0)
  const items = derived(() => search(query.value))
  const pick = (i: Item) => { close(); i.run() }
  const move = (by: number) => {
    const n = items.value.length
    if (!n) return
    at.value = (at.value + by + n) % n
    list!.querySelector(`[data-at="${at.value}"]`)?.scrollIntoView({ block: 'nearest' })
  }
  const key = (e: KeyboardEvent) => {
    if (e.key === 'ArrowDown') move(1)
    else if (e.key === 'ArrowUp') move(-1)
    else if (e.key === 'Enter') { const i = items.value[at.value]; if (i) pick(i) }
    else if (e.key === 'Escape') close()
    else return
    e.preventDefault()
    e.stopPropagation()
  }
  onMount(() => box!.focus())
  return (
    <div class="palette" role="dialog" aria-label="Command palette" data-testid="palette">
      <input ref={box} class="palette-in" role="combobox" aria-expanded="true" aria-controls="palette-list" aria-activedescendant={`palette-${at.value}`} placeholder="Type a command, view, panel or object" onInput={(e: Event) => { query.value = (e.currentTarget as HTMLInputElement).value; at.value = 0 }} onKeyDown={key} />
      <ul class="pb palette-list" id="palette-list" role="listbox" ref={list}>
        {items.value.map((i, n) => (
          <li key={i.key} id={`palette-${n}`} data-at={n} data-key={i.key} role="option" aria-selected={at.value === n ? 'true' : 'false'} onPointerDown={(e: Event) => { e.preventDefault(); pick(i) }}>
            <span class="palette-kind">{i.kind}</span><span class="palette-label">{i.label}</span>{i.keys && <kbd>{i.keys}</kbd>}
          </li>
        ))}
      </ul>
      <div class="palette-empty" hidden={items.value.length > 0}>Nothing matches.</div>
    </div>
  )
}

let closePalette: (() => void) | null = null

export function openPalette() {
  if (closePalette) { closePalette(); return }
  popover(560, 360, 72, (host, close) => {
    closePalette = close
    const stop = render(() => <Palette close={close} />, host)
    return () => { closePalette = null; stop() }
  })
}

