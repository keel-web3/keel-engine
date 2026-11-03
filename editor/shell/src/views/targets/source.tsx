// Source: the game's own Molten, opened at the line a value comes from. It reads the file again after every change
// the editor writes, so it shows what's on disk. [private]
import { effect, state } from 'weft'
import { ipc } from '../../store'
import { source } from './live'

const text = state<{ file: string; name: string; lines: string[]; error?: string } | null>(null)
const words = /\b(target|fix|use|module|kind|recipe|fn|const|state|screen|face|event|rule|draw|show|when|else|tier|rank)\b/

async function read(file: string) {
  const r = await ipc.invoke('setup-source', file)
  text.value = r.error ? { file, name: file, lines: [], error: r.error } : { file: r.file, name: r.name, lines: r.text.split('\n') }
}
ipc.on('play-list', () => { if (source.value) read(source.value.file) })

export const sourceHead = () => <span class="mono fl-dim">{text.value?.name ?? 'no file yet'}</span>

export function Source() {
  let box: HTMLDivElement | undefined
  effect(() => { const s = source.value; if (s) read(s.file) })
  // Brings the line into view once the file is in.
  effect(() => {
    const s = source.value, t = text.value
    if (!s || !t || t.file !== s.file) return
    requestAnimationFrame(() => box?.querySelector(`[data-l="${s.line}"]`)?.scrollIntoView({ block: 'center' }))
  })
  return (
    <div class="fl-fill">
      {!source.value && <p class="note dim3">Click a file and line in Setup, such as <span class="mono">game.mol:12</span>, to see the Molten it comes from.</p>}
      {text.value?.error && <p class="note ma-ask">{text.value.error}</p>}
      {text.value && !text.value.error && (
        <div class="pb fl-code">
          <div class="code" ref={box} data-testid="source" data-file={text.value.file}>
            {text.value.lines.map((t, i) => (
              <div key={i} class={source.value?.line === i + 1 ? 'cl hit' : 'cl'} data-l={i + 1}>
                <s>{i + 1}</s>
                <span class={/^\s*\/\//.test(t) ? 'c' : ''}>{t === '' ? ' ' : /^\s*\/\//.test(t) ? t : t.split(words).map((s, j) => (j % 2 ? <span key={j} class="k">{s}</span> : s))}</span>
              </div>
            ))}
          </div>
        </div>
      )}
    </div>
  )
}
