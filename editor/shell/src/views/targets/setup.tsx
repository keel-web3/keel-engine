// Target setup: for one target, what its machine forces, what the game's `target` sections set for its class and for
// it alone, and what the build ends up with, each value with the line of Molten it comes from. A fix is changed here
// without typing code: the change is tried on a copy of the game, and shows its diff, its art and its budgets first. [private]
import { derived, effect, onMount, state, untrack } from 'weft'
import { ipc, status } from '../../store'
import { SideView } from './art'
import { arts, checkFit, classLabel, fits, forgetGame, layers, loadArt, loadLayers, loadMachines, machines, pick, picked, showSource, type Art, type Field, type Final, type Fit, type Layers, type Limit, type Section } from './live'

const base = (f: string) => f.split(/[\\/]/).pop()!
const bytes = (n: number) => (n >= 1 << 20 ? `${+(n / (1 << 20)).toFixed(2)} MB` : n >= 1024 ? `${+(n / 1024).toFixed(1)} KB` : `${n} bytes`)
const count = (n: number) => n.toLocaleString('en-US')

/** Each budget a machine holds a game to, in words, and how its numbers read. */
const budgetWords: Record<string, [string, (n: number) => string]> = {
  rom: ['Cartridge or disc image', bytes], ram: ['Memory', bytes], wram: ['Work memory', bytes], vram: ['Video memory', bytes], texture: ['Texture memory', bytes],
  tris: ['Triangles a frame', count], lines: ['Scanlines a tick', count], tiles: ['Tiles', count], sprites: ['Hardware sprites', count], palettes: ['Sprite palettes', count], backdrop: ['Backdrop tiles', count],
}
const budgetName = (k: string) => budgetWords[k]?.[0] ?? k
const budgetValue = (k: string, n: number) => (budgetWords[k]?.[1] ?? count)(n)
const generateWords: Record<string, string> = { build: 'Everything is made when you build. Nothing is generated on the machine.', first_run: 'Made on the machine the first time the game runs, then kept.' }

// What a sprite fix takes on each class, as the compiler holds it.
const three = (cls: string) => cls === 'early-3d' || cls === 'fixed-gpu' || cls === 'early-shaders'
const views = ['one', 'four', 'eight', 'sixteen', 'top', 'side']
const fieldWords: Record<string, string> = { mesh: 'Triangles up close', far: 'Triangles far away', view: 'Views', size: 'Sheet size', colours: 'Colours a sprite', as: 'Name', style: 'Style' }
const viewWords: Record<string, string> = { one: 'one picture', four: 'four turns', eight: 'eight turns', sixteen: 'sixteen turns', top: 'from above', side: 'from the side' }
function fieldProblem(cls: string, f: Record<string, string>): string {
  if (!views.includes(f.view)) return `Views must be one of ${views.join(', ')}.`
  if (three(cls)) {
    if (f.size !== '16' && f.size !== '32') return 'A sheet here is 16 or 32 pixels.'
    if (!/^\d+$/.test(f.mesh ?? '0') || !/^\d+$/.test(f.far ?? '0')) return 'Triangles are whole numbers.'
    if (Number(f.far ?? 0) > Number(f.mesh ?? 0)) return 'Far away can\'t keep more triangles than up close.'
  }
  if (!/^[a-z_][a-z0-9_]*$/.test(f.as ?? 'x')) return 'A name is lower case letters, digits and _.'
  return ''
}
/** A fix's path as a person reads it: `ship(seed: 7, role: fighter).art` is the fighter's art, seed 7. */
const pathWords = (p: string) => p.replace(/\.art$/, '').replace(/^(\w+)\((.*)\)$/, (_m, r, args) => `${r} ${args.replace(/(\w+): /g, '$1 ')}`)

const editing = state<string | null>(null)
type Preview = { token?: string; file?: string; name?: string; shared?: boolean; where?: string; line?: number; diff?: { kind: string; text?: string; at?: number }[]; checked?: { ok: boolean; diagnostics?: { message: string; file?: string; span?: { line: number } }[] }; art?: Art | null; error?: string; message?: string }
const preview = state<Preview | null>(null)
const trying = state(false)

async function tryChange(id: string, change: object) {
  trying.value = true
  preview.value = await ipc.invoke('setup-preview', id, change)
  trying.value = false
}
async function applyChange(id: string) {
  const p = preview.value
  if (!p?.token) return
  const r = await ipc.invoke('setup-apply', p.token)
  if (r.error) { status.value = r.error; return }
  status.value = `Wrote ${base(r.file)}, line ${r.line || 1}`
  preview.value = null
  editing.value = null
  forgetGame()
  await loadMachines()
  loadLayers(id, true)
  loadArt(id, true)
  showSource(r.file, r.line || 1)
}

/** Words with `code` in them, the code set as code. */
const Words = ({ t }: { t: string }) => <>{t.split('`').map((x, i) => (i % 2 ? <span key={i} class="mono su-code">{x}</span> : x))}</>

/** A place in the game, as a link to its line. */
const Where = ({ file, line }: { file: string; line: number }) => (
  <button class="su-where mono" title={`${file}:${line}`} onClick={() => showSource(file, line)}>{base(file)}:{line}</button>
)

/** A row of what the machine forces: what, its value, and why. */
const Forced = ({ k, v, why }: { k: string; v: unknown; why?: string }) => (
  <div class="su-row su-forced"><span class="su-k">{k}</span><span class="su-v">{v}{why && <span class="su-why"><Words t={why} /></span>}</span></div>
)

function Machine({ l }: { l: () => Layers }) {
  const p = () => l().forced.profile
  const c = () => l().forced.cls
  const t = () => l().target
  return (
    <div class="su-layer" data-testid="setup-machine">
      <div class="su-head"><span class="su-lock" aria-hidden="true">■</span><b>Set by the machine</b><span class="dim3">{t().label} fixes these. The game can't change them.</span>
        {p() && <button class="su-where mono" title={p()!.file} onClick={() => ipc.send('setup-reveal', p()!.file)}>{base(p()!.file)}</button>}</div>
      {c() && <Forced k="Class" v={c()!.label} why={c()!.section ? `Every ${c()!.label} machine shares one cut of the game, its \`target ${c()!.section}\` section.` : 'It takes the game as it is.'} />}
      {c() && <Forced k="Numbers" v={c()!.numbers} />}
      {c() && <Forced k="Art" v={c()!.art} />}
      {p()?.art?.style && <Forced k="Art style" v={p()!.art!.style} why={p()!.art!.why ? `Why: ${p()!.art!.why}.` : ''} />}
      {p() && <Forced k="Made" v={generateWords[p()!.generate] ?? p()!.generate} />}
      {p() && Object.keys(p()!.budgets).length > 0 && (
        <div class="su-row su-forced" data-testid="setup-budgets"><span class="su-k">Budgets</span><span class="su-v su-budgets">{Object.entries(p()!.budgets).map(([k, n]) => <span key={k}><b>{budgetValue(k, n)}</b> {budgetName(k).toLowerCase()}</span>)}</span></div>
      )}
      {p()?.toolchain && <Forced k="Toolchain" v={`${p()!.toolchain!.name}${p()!.toolchain!.version ? ` ${p()!.toolchain!.version}` : ''}`} why={t().locked ? 'Needs its private pack.' : t().elsewhere ? 'Builds on the PC.' : t().ready ? 'Builds on this computer.' : t().why} />}
      {t().testerFiles.length > 0 && <Forced k="Your files" v={t().testerFiles.map((f) => `${f.file}${f.have ? ' (have it)' : ' (needed)'}`).join(', ')} why="From your own console. KEEL never downloads them." />}
      <Forced k="Proven" v={t().proven.length ? t().proven.join('; ') : 'Not on an emulator yet'} />
    </div>
  )
}

/** A fix line's fields as chips. */
const Chips = ({ fields, other }: { fields: Field[]; other?: Field[] }) => (
  <span class="su-chips">{fields.map((f) => {
    const was = other?.find((o) => o.name === f.name)
    return <span key={f.name} class={`su-chip${was && was.value !== f.value ? ' changed' : ''}`} title={fieldWords[f.name] ?? f.name}>{f.name} <b>{f.value}</b></span>
  })}</span>
)

/** One section of the game's: where it is, what it stands for, its fix lines and the pieces it cuts. */
function Sec({ s, l, layer }: { s: Section; l: () => Layers; layer: 'class' | 'machine' }) {
  const t = () => l().target
  const finalOf = (path: string) => l().game!.final.find((f) => f.path === path)
  // Named by its class, as `target early3d` is. An old name such as `target n64` stands for every class with that cut.
  const named = () => s.classes.length === 1 && s.classes[0].replace(/-/g, '') === s.name
  return (
    <div class="su-sec" data-testid={`setup-section-${s.name}`}>
      <div class="su-sec-head"><span class="mono">target {s.name}</span><Where file={s.file} line={s.line} />{s.shared && <span class="su-shared" title="A change here reaches every game that uses this module">shared module</span>}
        {layer === 'class' && !named() && <span class="dim3" data-testid="setup-stands">stands for every {s.classes.map((c) => classLabel[c] ?? c).join(', ')} machine</span>}</div>
      {s.fixes.map((f) => {
        const won = layer === 'class' && finalOf(f.path)?.layer === 'machine'
        return (
          <div key={f.path} class={`su-fix${won ? ' lost' : ''}`}>
            <span class="su-path">{pathWords(f.path)}</span><Chips fields={f.fields} />{f.value && <span class="mono">= {f.value}</span>}
            {won && <span class="su-tag dim3">{t().label}'s own wins</span>}
            {layer === 'machine' && finalOf(f.path)?.over && <span class="su-tag su-wins">wins over target {finalOf(f.path)!.over!.from}</span>}
            <Where file={s.file} line={f.line} />
          </div>
        )
      })}
      {s.pieces.length > 0 && <div class="su-pieces dim3">Its own version of {s.pieces.slice(0, 6).map((p) => `${p.kind} ${p.name}`).join(', ')}{s.pieces.length > 6 ? `, and ${s.pieces.length - 6} more` : ''}.</div>}
    </div>
  )
}

/** One layer of the game's own: its sections for this target's class, or for this machine alone. */
function GameLayer({ l, layer }: { l: () => Layers; layer: 'class' | 'machine' }) {
  const t = () => l().target
  const cls = () => l().forced.cls
  const mine = () => l().game?.applied.filter((s) => s.layer === layer) ?? []
  const empty = () => (layer === 'class'
    ? `Nothing yet. A fix for every ${cls()?.label ?? ''} machine goes in a \`target ${cls()?.section ?? ''}\` section.`
    : `Nothing for ${t().label} alone yet. A fix here goes in a \`target ${t().id}\` section, and wins over the class's.`)
  return (
    <div class={`su-layer su-${layer}`} data-testid={`setup-game-${layer}`}>
      <div class="su-head"><span class={`su-dot ${layer}`} aria-hidden="true" /><b>{layer === 'class' ? `Your game, for every ${cls()?.label ?? ''} machine` : `Your game, for ${t().label} only`}</b></div>
      {mine().length === 0 ? <p class="note dim3"><Words t={empty()} /></p> : mine().map((s) => <Sec key={`${s.file}:${s.line}`} s={s} l={l} layer={layer} />)}
    </div>
  )
}

/** Changing one fix line: its fields, and which machines it's for. */
function Edit({ l, f }: { l: () => Layers; f: Final }) {
  const t = () => l().target
  const cls = () => l().forced.cls
  // A snapshot: the line as it was when Change was clicked.
  const draft = state<Record<string, string>>(untrack(() => Object.fromEntries(f.fields.map((x) => [x.name, x.value]))))
  // As the design says: when you look at one machine, a change is for that machine unless you say otherwise.
  const scope = state<'machine' | 'class'>('machine')
  const problem = derived(() => (f.kind === 'art' ? fieldProblem(t().cls, draft.value) : ''))
  const set = (k: string, v: string) => { draft.value = { ...draft.value, [k]: v }; preview.value = null }
  const fields = () => {
    const names = [...f.fields.map((x) => x.name), ...(three(t().cls) ? ['mesh', 'far'] : []).filter((k) => !f.fields.some((x) => x.name === k))]
    return names.map((name) => ({ name, value: draft.value[name] ?? '0' }))
  }
  const input = (name: string) => {
    if (name === 'view') return <select data-testid="setup-edit-view" value={draft.value.view} onChange={(e: Event) => set('view', (e.currentTarget as HTMLSelectElement).value)}>{views.map((v) => <option key={v} value={v} selected={v === draft.value.view}>{v} · {viewWords[v]}</option>)}</select>
    if (name === 'size' && three(t().cls)) return <select data-testid="setup-edit-size" onChange={(e: Event) => set('size', (e.currentTarget as HTMLSelectElement).value)}>{['16', '32'].map((v) => <option key={v} value={v} selected={v === draft.value.size}>{v} pixels</option>)}</select>
    if (name === 'size' || name === 'colours') return <span class="su-fixed" title={`${cls()?.label} holds every sprite to this`}>{draft.value[name]} <span class="dim3">set by {cls()?.label}</span></span>
    return <input data-testid={`setup-edit-${name}`} value={draft.value[name] ?? ''} inputMode={name === 'mesh' || name === 'far' ? 'numeric' : 'text'} onInput={(e: Event) => set(name, (e.currentTarget as HTMLInputElement).value.trim())} />
  }
  const go = () => tryChange(t().id, { path: f.path, fields: fields(), scope: scope.value })
  return (
    <div class="su-edit" data-testid="setup-edit">
      <div class="su-edit-grid">
        {fields().map((x) => <label key={x.name}><span>{fieldWords[x.name] ?? x.name}</span>{input(x.name)}</label>)}
      </div>
      <div class="su-scope" role="radiogroup" aria-label="Which machines">
        <span class="dim">For</span>
        <label><input type="radio" name="su-scope" data-testid="setup-scope-machine" checked={scope.value === 'machine'} onChange={() => { scope.value = 'machine'; preview.value = null }} />{t().label} only <span class="dim3">target {t().id}</span></label>
        <label><input type="radio" name="su-scope" data-testid="setup-scope-class" checked={scope.value === 'class'} onChange={() => { scope.value = 'class'; preview.value = null }} />Every {cls()?.label} machine <span class="dim3">target {cls()?.section}</span></label>
      </div>
      {problem.value && <p class="note ma-ask" data-testid="setup-problem">{problem.value}</p>}
      <div class="su-acts">
        <button class="btn" data-testid="setup-try" disabled={!!problem.value || trying.value} onClick={go}>{trying.value ? 'Trying it…' : 'Try it'}</button>
        <button class="btn ghost" onClick={() => { editing.value = null; preview.value = null }}>Cancel</button>
        <span class="dim3">Nothing is written until you apply it.</span>
      </div>
    </div>
  )
}

/** What a change would do: the source diff, whether it checks, its art, and its budgets on request. */
function Preview({ l }: { l: () => Layers }) {
  const p = () => preview.value!
  const t = () => l().target
  const fitKey = () => `${t().id}@${p().token}`
  const now = derived(() => { const a = arts.value[t().id]; return a && a !== 'loading' && !a.error && !a.example ? a : null })
  return (
    <div class="su-preview" data-testid="setup-preview">
      {p().error === 'rename' ? (
        <>
          <p class="note ma-ask" data-testid="setup-rename"><Words t={p().message ?? ''} /></p>
          <div class="su-acts"><button class="btn" data-testid="setup-rename-try" onClick={() => tryChange(t().id, { rename: true })}>Write them by class names</button><span class="dim3">Every machine builds what it built before.</span></div>
        </>
      ) : p().error ? (
        <p class="note ma-ask" data-testid="setup-preview-error">{p().error}</p>
      ) : (
        <>
          <div class="su-sec-head"><b><Words t={p().where ?? ''} /></b><span class="mono">{p().name}</span>{p().shared && <span class="su-shared">shared module: other games change too</span>}</div>
          <div class="su-diff mono" data-testid="setup-diff">
            {p().diff!.map((r, i) => (r.kind === 'gap' ? <div key={i} class="su-gap">⋯</div> : <div key={i} class={`su-d ${r.kind}`}><s>{r.kind === 'del' ? '' : r.at}</s><i>{r.kind === 'add' ? '+' : r.kind === 'del' ? '−' : ' '}</i><span>{r.text || ' '}</span></div>))}
          </div>
          {p().checked!.ok ? <p class="note ma-ok" data-testid="setup-checked">Molten checks it for {t().label}.</p> : (
            <ul class="ma-list ma-ask" data-testid="setup-check-errors">{p().checked!.diagnostics!.map((d, i) => <li key={i}>{d.message}{d.span?.line ? ` (line ${d.span.line})` : ''}</li>)}</ul>
          )}
          {p().art && p().art!.after && (
            <div class="ma-sides both" data-testid="setup-art">
              {now.value?.after ? <SideView a={now.value} which="after" title="Now" /> : <div class="ma-side dim3">The art now is still being made.</div>}
              <SideView a={p().art!} which="after" title="With this change" />
            </div>
          )}
          <Budgets id={() => t().id} keyOf={fitKey} token={() => p().token} />
          <div class="su-acts">
            <button class="btn" data-testid="setup-apply" disabled={!p().checked!.ok} onClick={() => applyChange(t().id)}>Apply to {p().name}</button>
            <button class="btn ghost" onClick={() => { preview.value = null }}>Back</button>
          </div>
        </>
      )}
    </div>
  )
}

/** Each budget as a meter, once a build has measured it. */
function Budgets({ id, keyOf, token }: { id: () => string; keyOf: () => string; token: () => string | undefined }) {
  const f = derived(() => fits.value[keyOf()] ?? null)
  const meter = (m: Limit) => {
    const share = m.used === null ? 0 : m.used / m.budget
    return (
      <div key={m.name} class={`su-meter${m.used === null ? ' unknown' : share > 1 ? ' over' : share > 0.9 ? ' near' : ''}`} data-testid={`meter-${m.name}`} title={m.how}>
        <span class="su-k">{budgetName(m.name)}</span>
        <span class="su-bar"><i style={{ width: `${Math.min(100, share * 100)}%` }} /></span>
        <span class="su-n">{m.used === null ? '?' : budgetValue(m.name, m.used)} of {budgetValue(m.name, m.budget)}</span>
      </div>
    )
  }
  return (
    <div class="su-fit" data-testid="setup-fit">
      {f.value === null && <div class="su-acts"><button class="btn ghost" data-testid="setup-fit-check" onClick={() => checkFit(id(), token())}>Check budgets</button><span class="dim3">Builds for the machine with its toolchain, to measure.</span></div>}
      {f.value === 'loading' && <p class="note">Building to measure…</p>}
      {f.value && f.value !== 'loading' && (f.value as Fit).error && <p class="note ma-ask">{(f.value as Fit).error}</p>}
      {f.value && f.value !== 'loading' && !(f.value as Fit).error && (
        <>
          {(f.value as Fit).limits.map(meter)}
          <p class="note dim3">{(f.value as Fit).unit.replace(/^./, (c) => c.toUpperCase())}. {(f.value as Fit).limits.some((m) => m.used === null) ? 'A ? is measured only by an emulator replay.' : ''}</p>
        </>
      )}
    </div>
  )
}

/** What the build uses: each fix as it ends up, from whichever section set it last. */
function Result({ l }: { l: () => Layers }) {
  const t = () => l().target
  const g = () => l().game!
  return (
    <div class="su-layer su-final" data-testid="setup-final">
      <div class="su-head"><b>What the build uses</b><span class="dim3">Built from: <span class="mono" data-testid="setup-built-from">{g().applied.length ? [...new Set(g().applied.map((s) => s.name))].join(' + ') : 'the game as it is'}</span></span></div>
      {g().final.length === 0 && <p class="note dim3">No fix lines reach {t().label}, so it builds the game as its sections cut it, with nothing changed per ship.</p>}
      {g().final.map((f) => (
        <div key={`${f.path}|${f.from}|${f.fields.map((x) => x.value).join(' ')}`} class="su-final-row" data-testid={`setup-fix-${f.fields.find((x) => x.name === 'as')?.value ?? f.path}`}>
          <div class="su-fix">
            <span class={`su-dot ${f.layer}`} title={f.layer === 'machine' ? `Set for ${t().label} alone` : 'Set for the whole class'} />
            <span class="su-path">{pathWords(f.path)}</span><Chips fields={f.fields} other={f.over?.fields} />
            <span class={`su-from ${f.layer}`}>from target {f.from}{f.over ? `, over target ${f.over.from}` : ''}</span>
            <Where file={f.file} line={f.line} />
            {f.kind === 'art' ? <button class="btn ghost" data-testid="setup-change" disabled={editing.value !== null && editing.value !== f.path} onClick={() => { editing.value = editing.value === f.path ? null : f.path; preview.value = null }}>{editing.value === f.path ? 'Close' : 'Change'}</button> : <span class="dim3">change it in the source</span>}
          </div>
          {editing.value === f.path && <Edit l={l} f={f} />}
          {editing.value === f.path && preview.value && <Preview l={l} />}
        </div>
      ))}
      {preview.value?.error === 'rename' && editing.value === null && <Preview l={l} />}
      <Budgets id={() => t().id} keyOf={() => t().id} token={() => undefined} />
    </div>
  )
}

export const setupHead = () => <span class="st live">from molten sections</span>

export function Setup() {
  onMount(() => { if (!machines.value.length) loadMachines() })
  effect(() => { if (picked.value) { loadLayers(picked.value); loadArt(picked.value) } })
  effect(() => { picked.value; editing.value = null; preview.value = null })
  const l = derived(() => { const v = layers.value[picked.value]; return v && v !== 'loading' ? v : null })
  const ready = derived(() => (l.value && !l.value.error ? l.value : null))
  return (
    <div class="pb ma su" data-testid="target-setup">
      <div class="scrub">
        <select aria-label="Target" data-testid="setup-target" onChange={(e: Event) => pick((e.currentTarget as HTMLSelectElement).value)}>
          {machines.value.map((x) => <option key={x.id} value={x.id} selected={x.id === picked.value}>{x.label}</option>)}
        </select>
        <span class="dim3">{ready.value?.game ? `in ${ready.value.game.name}` : ''}</span>
        <span class="sp" />
        <button class="btn ghost" title="Read the game again" data-testid="setup-again" onClick={() => loadLayers(picked.value, true)}>↻</button>
      </div>
      {layers.value[picked.value] === 'loading' && <p class="note">Reading the game…</p>}
      {l.value?.error && <p class="note ma-ask">{l.value.error}</p>}
      {ready.value && <Machine l={() => ready.value!} />}
      {ready.value && !ready.value.game && <p class="note ma-ask" data-testid="setup-no-game">This project has no game yet. Pick one in the Game menu at the top.</p>}
      {ready.value?.game?.error && <p class="note ma-ask">{ready.value.game.error}</p>}
      {ready.value?.game && !ready.value.game.error && (
        <>
          <GameLayer l={() => ready.value!} layer="class" />
          <GameLayer l={() => ready.value!} layer="machine" />
          <Result l={() => ready.value!} />
        </>
      )}
    </div>
  )
}
