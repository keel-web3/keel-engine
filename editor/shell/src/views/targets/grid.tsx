// Every target Molten knows, as a card: its art, how it builds here, and what it's been proven on. A click shows its
// art in Machine art. [private]
import { derived, effect, onMount, state } from 'weft'
import { revealPanel } from '../../Dock'
import { paint, type Picture } from './draw'
import { arts, classLabel, gameReach, hasPictures, listError, loadArt, loadMachines, machineStand, machines, pick, picked, type Machine } from './live'

const only = state<'art' | 'all'>('art')

/** The card's picture: the first sprite after the machine's rules, or its first texture page. */
export function Thumb({ id }: { id: string }) {
  let c: HTMLCanvasElement | undefined
  const pic = derived((): Picture | null => {
    const a = arts.value[id]
    if (!a || a === 'loading' || a.error || !a.after) return null
    return a.after.backdrop ?? a.after.pages?.[0] ?? a.after.sprites[0] ?? null
  })
  onMount(() => {
    // A card's art is made once the card has stayed on screen a moment, not for every target at once, nor in passing.
    let wait = 0
    const seen = new IntersectionObserver(([e]) => {
      clearTimeout(wait)
      if (e.isIntersecting) wait = window.setTimeout(() => { seen.disconnect(); loadArt(id) }, 300)
    })
    seen.observe(c!)
    effect(() => {
      const p = pic.value
      if (!p) return
      paint(c!, p, 1)
      c!.style.width = '100%'
      c!.style.height = '100%'
    })
    return () => { clearTimeout(wait); seen.disconnect() }
  })
  return <canvas ref={c} class="ma-px" />
}

/** Whether the card's machine has its own art rules, once its art is in. */
function RulesLine({ id }: { id: string }) {
  const a = derived(() => { const v = arts.value[id]; return v && v !== 'loading' && !v.error ? v : null })
  return <>{a.value && <span class={a.value.rules ? 'pass' : 'pass n'}>{a.value.rules ? 'Own art rules' : 'No art rules yet'}{a.value.example ? ' · example game' : ''}</span>}</>
}

/** The machine's line: KEEL's own proof of it, never the open game's. */
const standing = (m: Machine) => {
  const st = machineStand(m)
  return `This machine: ${st.builds}${st.proof ? `, proven by KEEL's own test (${st.proof})` : ', not proven yet'}`
}

export function Grid() {
  onMount(() => { loadMachines() })
  const shown = derived(() => machines.value.filter((m) => only.value === 'all' || hasPictures(m.cls)))
  return (
    <>
      <div class="scrub">
        <b style={{ 'font-weight': '500' }}>Targets</b>
        <div class="fseg">
          <button class={only.value === 'art' ? 'on' : ''} data-testid="targets-art" onClick={() => { only.value = 'art' }}>With pictures</button>
          <button class={only.value === 'all' ? 'on' : ''} data-testid="targets-all" onClick={() => { only.value = 'all' }}>All</button>
        </div>
        <span class="dim">Pick one to see its art, its rules and where it stands.</span>
      </div>
      {listError.value && <p class="note">{listError.value}</p>}
      <div class="tgrid" data-testid="targets-grid">
        {shown.value.map((m) => {
          return (
            <button key={m.id} class="tc" data-target={m.id} aria-selected={picked.value === m.id} onClick={() => { pick(m.id); revealPanel('Machine art') }}>
              <div class="im">{hasPictures(m.cls) && !m.locked ? <Thumb id={m.id} /> : <span class="dim3">{m.locked ? 'Private pack' : 'No pictures yet'}</span>}</div>
              <div class="m">
                <span class="nm">{m.label}<span class="mono dim3">{classLabel[m.cls] ?? m.cls}</span></span>
                {gameReach(m) && <span class={gameReach(m)!.ok ? 'pass' : 'pass n'} data-testid={`card-game-${m.id}`} title={gameReach(m)!.long}>{gameReach(m)!.short}</span>}
                <span class="dim" data-testid={`card-machine-${m.id}`} title={standing(m)}>{standing(m)}</span>
                {hasPictures(m.cls) && !m.locked && <RulesLine id={m.id} />}
              </div>
            </button>
          )
        })}
      </div>
    </>
  )
}
