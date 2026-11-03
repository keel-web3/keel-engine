// Source: the game's own Molten, opened at the line a value comes from. It reads the file again after every change
// the editor writes, so it shows what's on disk. `molten lsp` gives its problems, its outline, what a name is on a
// click, and where it's defined on Cmd or Ctrl and a click. [private]
import { effect, state } from 'weft'
import { ipc } from '../../store'
import { showSource, source } from './live'

type Diag = { range: { start: { line: number; character: number } }; severity?: number; message: string; code?: string }
type Sym = { name: string; kind: number; range?: { start: { line: number } }; selectionRange?: { start: { line: number } }; location?: { range: { start: { line: number } } }; children?: Sym[] }
const problems = state<Diag[]>([])
const outline = state<{ name: string; line: number; depth: number }[]>([])
const hover = state<{ line: number; text: string } | null>(null)
const flat = (list: Sym[], depth = 0): { name: string; line: number; depth: number }[] => list.flatMap((x) => [
  { name: x.name, line: (x.selectionRange ?? x.range ?? x.location!.range).start.line + 1, depth }, ...flat(x.children ?? [], depth + 1)])
ipc.on('lsp-diagnostics', (_e: unknown, d: { file: string; diagnostics: Diag[] }) => { if (text.value && d.file === text.value.file) problems.value = d.diagnostics })
async function readCode(file: string) {
  hover.value = null
  const [d, sy] = await Promise.all([ipc.invoke('lsp-check', file), ipc.invoke('lsp-symbols', file)])
  problems.value = d.diagnostics ?? []
  outline.value = flat(sy ?? [])
}
const plain = (h: any) => (typeof h?.contents === 'string' ? h.contents : h?.contents?.value ?? (Array.isArray(h?.contents) ? h.contents.map((c: any) => c.value ?? c).join('\n') : '')).replace(/```\w*\n?/g, '').trim()
/** The line and column under a click. */
function placeOf(e: MouseEvent) {
  const row = (e.target as HTMLElement).closest('[data-l]') as HTMLElement | null
  if (!row) return null
  const doc = row.ownerDocument as any
  const r = doc.caretRangeFromPoint?.(e.clientX, e.clientY)
  let col = 1
  if (r) {
    const span = row.querySelector('span')!
    const pre = doc.createRange()
    pre.setStart(span, 0)
    pre.setEnd(r.startContainer, r.startOffset)
    col = pre.toString().length + 1
  }
  return { line: Number(row.dataset.l), col }
}
async function clicked(e: MouseEvent) {
  const at = placeOf(e), t = text.value
  if (!at || !t) return
  if (e.metaKey || e.ctrlKey) {
    const d = await ipc.invoke('lsp-definition', t.file, at.line, at.col)
    if (d) showSource(d.file, d.line)
    return
  }
  const h = await ipc.invoke('lsp-hover', t.file, at.line, at.col)
  hover.value = h ? { line: at.line, text: plain(h) } : null
}

const text = state<{ file: string; name: string; lines: string[]; error?: string } | null>(null)
const words = /\b(target|fix|use|module|kind|recipe|fn|const|state|screen|face|event|rule|draw|show|when|else|tier|rank)\b/

async function read(file: string) {
  const r = await ipc.invoke('setup-source', file)
  text.value = r.error ? { file, name: file, lines: [], error: r.error } : { file: r.file, name: r.name, lines: r.text.split('\n') }
  if (!r.error) readCode(r.file)
}
ipc.on('play-list', () => { if (source.value) read(source.value.file) })

export const sourceHead = () => <span class="mono fl-dim">{text.value?.name ?? 'no file yet'}</span>

export function Source(props: { hint?: string } = {}) {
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
      {!source.value && (props.hint ? <p class="note dim3">{props.hint}</p> : <p class="note dim3">Click a file and line in Setup, such as <span class="mono">game.mol:12</span>, to see the Molten it comes from.</p>)}
      {text.value?.error && <p class="note ma-ask">{text.value.error}</p>}
      {text.value && !text.value.error && (
        <div class="pb fl-code">
          {problems.value.length > 0 && (
            <div class="src-problems" data-testid="source-problems">
              {problems.value.map((d, i) => <button key={i} class={`src-p${d.severity === 1 ? ' err' : ''}`} onClick={() => showSource(text.value!.file, d.range.start.line + 1)}><span class="mono">{d.range.start.line + 1}</span> {d.message}</button>)}
            </div>
          )}
          {outline.value.length > 0 && (
            <select class="src-outline" data-testid="source-outline" onChange={(e: Event) => { const v = Number((e.currentTarget as HTMLSelectElement).value); if (v) showSource(text.value!.file, v) }}>
              <option value="0">Go to…</option>
              {outline.value.map((o, i) => <option key={i} value={o.line}>{'  '.repeat(o.depth)}{o.name}</option>)}
            </select>
          )}
          {hover.value?.text && <pre class="src-hover" data-testid="source-hover">{hover.value.text}</pre>}
          <div class="code" ref={box} data-testid="source" data-file={text.value.file} onClick={clicked}>
            {text.value.lines.map((t, i) => (
              <div key={i} class={`cl${source.value?.line === i + 1 ? ' hit' : ''}${problems.value.some((d) => d.range.start.line === i) ? ' bad' : ''}`} data-l={i + 1} title={problems.value.filter((d) => d.range.start.line === i).map((d) => d.message).join('\n')}>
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
