// The game's own settings from its molten.json: deterministic or not, and the weight a piece with no word takes. Setup
// sets them for the whole game, Pipelines per target, and each says what a target ends with and what set it. Molten
// checks every change, and one it refuses is put back. [private]
import { state } from 'weft'
import { revealPanel } from '../../Dock'
import { ipc, status } from '../../store'

type TargetConfig = {
  id: string; label: string; cls: string
  deterministic: boolean; deterministicFrom: string; deterministicWhy: string; clock: boolean; entropy: boolean
  weight: string; weightFrom: string; weightWhy: string
  own: { deterministic: boolean | null; weight: string | null }
}
export type Config = {
  file: string; words: string[]
  deterministic: boolean; deterministicWhy: string; saysDeterministic: boolean
  weight: string; weightWhy: string; saysWeight: boolean
  targets: TargetConfig[]; refused?: string; error?: string
}

export const config = state<Config | null>(null)
const saving = state(false)
let asked = 0
export async function loadConfig() {
  const mine = ++asked
  const r = await ipc.invoke('game-config')
  if (mine === asked) config.value = r
}
ipc.on('play-list', () => { if (asked && !saving.value) loadConfig() })

/** Saves one value. The control is set back to what molten.json then says: a refused value leaves the state as it was,
 *  so nothing else would redraw the box the person just changed. */
async function change(c: { key: 'deterministic' | 'weight'; value: boolean | string | null; target?: string }, el?: HTMLInputElement | HTMLSelectElement) {
  saving.value = true
  const r = await ipc.invoke('game-config-set', c)
  saving.value = false
  asked += 1
  if (!r.error) config.value = r
  const now = config.value
  if (el && now && !now.error) {
    const t = c.target ? now.targets.find((x) => x.id === c.target) : null
    if (el instanceof HTMLInputElement) el.checked = now.deterministic
    else if (t) el.value = c.key === 'weight' ? t.own.weight ?? '' : t.own.deterministic === null ? '' : t.own.deterministic ? 'yes' : 'no'
  }
  if (r.error) { status.value = r.error; return }
  status.value = r.refused ? `Molten refused it, so molten.json is as it was: ${r.refused}` : `Saved in ${r.file.split('/').slice(-2).join('/')}`
}

/** What each level lets a pipeline do with a piece. */
export const weightWords: Record<string, string> = {
  core: 'must hold on every pipeline, or the build stops',
  faithful: 'as true as each machine allows',
  close: 'a close stand-in is fine',
  loose: 'a looser stand-in is fine',
  extra: 'a pipeline may leave it out',
}
const fromWords: Record<string, string> = { 'project default': 'the game', 'target override': 'its targets entry', 'forced by target': 'the machine' }
const from = (f: string) => fromWords[f] ?? f

/** Why the last change didn't stay: Molten refused it, and molten.json is as it was. */
export const Refused = () => <>{config.value?.refused && <p class="note ma-ask" data-testid="settings-refused">Molten refused it, so molten.json is as it was. {config.value.refused}</p>}</>

/** Setup's block: the game's two settings, and what the picked target ends with. */
export function GameSettings({ id }: { id: () => string }) {
  const c = () => config.value
  const t = () => c()?.targets.find((x) => x.id === id()) ?? null
  return (
    <div class="su-layer" data-testid="setup-game-settings">
      <div class="su-head"><b>Set by the game</b><span class="dim3">in its molten.json, for every target unless a target says otherwise</span></div>
      <Refused />
      {!c() ? <p class="note dim3">Reading molten.json…</p> : c()!.error ? <p class="note ma-ask" data-testid="setup-settings-error">{c()!.error}</p> : (
        <>
          <div class="su-row">
            <span class="su-k">Deterministic</span>
            <span class="su-v">
              <label class="su-switch"><input type="checkbox" data-testid="setup-deterministic" disabled={saving.value} checked={c()!.deterministic} onChange={(e: Event) => { const el = e.currentTarget as HTMLInputElement; change({ key: 'deterministic', value: el.checked }, el) }} />
                {c()!.deterministic ? 'Yes: a replay is a proof, the same inputs give the same game on every machine' : 'No: rules may read the clock and randomness, so a replay is a smoke run, not a proof'}</label>
              <span class="su-why dim3">{c()!.deterministicWhy}.</span>
            </span>
          </div>
          <div class="su-row">
            <span class="su-k">Default weight</span>
            <span class="su-v">
              <span class="fseg su-weights" role="radiogroup" aria-label="Default weight">
                {c()!.words.map((w) => <button key={w} role="radio" aria-checked={c()!.weight === w} class={c()!.weight === w ? 'on' : ''} data-testid={`setup-weight-${w}`} disabled={saving.value} title={weightWords[w]} onClick={() => change({ key: 'weight', value: w })}>{w}</button>)}
              </span>
              <span class="su-why">A piece with no word is {c()!.weight}: {weightWords[c()!.weight]}. <span class="dim3">{c()!.weightWhy}.</span></span>
            </span>
          </div>
          {t() ? (
            <div class="su-row" data-testid="setup-target-settings">
              <span class="su-k">{t()!.label}</span>
              <span class="su-v">
                <span>{t()!.deterministic ? 'Deterministic' : 'Not deterministic'}, from {from(t()!.deterministicFrom)} · weight {t()!.weight}, from {from(t()!.weightFrom)}</span>
                <span class="su-why"><button class="btn ghost" data-testid="setup-per-target" onClick={() => revealPanel('Pipelines')}>Change per target in Pipelines</button></span>
              </span>
            </div>
          ) : <div class="su-row"><span class="su-k" /><span class="su-v dim3">molten.json's targets don't name this one, so it takes the game's.</span></div>}
        </>
      )}
    </div>
  )
}

/** Pipelines' cells: a target's own value, or the one it takes; a machine that decides for itself is locked. */
export function DeterministicCell({ id }: { id: string }) {
  const t = () => config.value?.targets?.find((x) => x.id === id) ?? null
  const forced = () => t()?.deterministicFrom === 'forced by target'
  const pick = (el: HTMLSelectElement) => change({ key: 'deterministic', target: id, value: el.value === '' ? null : el.value === 'yes' }, el)
  return (
    <td class="pl-c">
      {!t() ? <span class="pl-none" title="Not in molten.json's targets">—</span> : (
        <select class={`pl-set${t()!.own.deterministic !== null ? ' own' : ''}`} data-testid={`pl-det-${id}`} disabled={forced() || saving.value} title={`${t()!.deterministicWhy}${!t()!.clock || !t()!.entropy ? `. ${t()!.label} has no ${!t()!.clock ? 'clock' : 'randomness'}, so a game that reads one can't be built for it as not deterministic` : ''}`} onChange={(e: Event) => pick(e.currentTarget as HTMLSelectElement)}>
          <option value="" selected={t()!.own.deterministic === null}>{forced() ? 'always' : t()!.own.deterministic === null ? `${t()!.deterministic ? 'yes' : 'no'} · ${from(t()!.deterministicFrom)}` : 'as the game'}</option>
          {!forced() && <option value="yes" selected={t()!.own.deterministic === true}>yes</option>}
          {!forced() && <option value="no" selected={t()!.own.deterministic === false}>no</option>}
        </select>
      )}
    </td>
  )
}
export function WeightCell({ id }: { id: string }) {
  const t = () => config.value?.targets?.find((x) => x.id === id) ?? null
  return (
    <td class="pl-c">
      {!t() ? <span class="pl-none" title="Not in molten.json's targets">—</span> : (
        <select class={`pl-set${t()!.own.weight !== null ? ' own' : ''}`} data-testid={`pl-weight-${id}`} disabled={saving.value} title={t()!.weightWhy} onChange={(e: Event) => { const el = e.currentTarget as HTMLSelectElement; change({ key: 'weight', target: id, value: el.value || null }, el) }}>
          <option value="" selected={t()!.own.weight === null}>{t()!.own.weight === null ? `${t()!.weight} · ${from(t()!.weightFrom)}` : 'as the game'}</option>
          {(config.value?.words ?? []).map((w) => <option key={w} value={w} selected={t()!.own.weight === w} title={weightWords[w]}>{w}</option>)}
        </select>
      )}
    </td>
  )
}
