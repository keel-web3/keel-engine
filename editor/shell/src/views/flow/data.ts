import { state } from 'weft'

export type Node = { id: string; x: number; y: number; kind: string; title: string; value: string; tier?: 'core' | 'feature'; image?: boolean }

export const NODES: Node[] = [
  { id: 'input', x: 20, y: 70, kind: 'in', title: 'Player input', value: 'stick · fire' },
  { id: 'hands', x: 205, y: 70, kind: 'let', title: 'hands', value: 'stick 0.71' },
  { id: 'fly', x: 395, y: 100, kind: 'rule', title: 'Ship.fly', value: '1 row · 0.4 µs', tier: 'core' },
  { id: 'flight', x: 590, y: 70, kind: 'var', title: 'flight', value: '902 km · 50 m/s' },
  { id: 'speed', x: 785, y: 70, kind: 'let', title: 'speed', value: '50' },
  { id: 'lim', x: 785, y: 190, kind: 'always', title: 'speed ≤ limit', value: 'holds' },
  { id: 'hit', x: 20, y: 260, kind: 'event', title: 'hit', value: 'none this tick' },
  { id: 'parts', x: 205, y: 260, kind: 'var', title: 'parts', value: 'intact' },
  { id: 'eng', x: 395, y: 260, kind: 'let', title: 'engines', value: '1.00' },
  { id: 'rec', x: 205, y: 420, kind: 'rule', title: 'Ship.recharge', value: '1 row', tier: 'feature' },
  { id: 'sh', x: 395, y: 420, kind: 'var', title: 'shield', value: '100%' },
  { id: 'art', x: 590, y: 300, kind: 'recipe', title: 'ship_art', value: 'level full', image: true },
]

export const WIRES: [string, string][] = [['input', 'hands'], ['hands', 'fly'], ['fly', 'flight'], ['flight', 'speed'], ['speed', 'lim'], ['hit', 'parts'], ['parts', 'eng'], ['eng', 'fly'], ['rec', 'sh'], ['eng', 'art']]
export const LIVE = (a: string, b: string) => (a === 'eng' && b === 'fly') || a === 'hands' || b === 'flight'

export const CODE: [string, string][] = [['c', '// The ship. Each rule is one loop over the table.'], ['', ''], ['', 'kind Ship {'], ['', '  key id: Id'], ['', '  tier core'], ['', ''], ['', '  art design = ship_art(seed, role)'], ['', ''], ['', '  var flight: Flight = start'], ['', '  var parts: Damage = damage.intact(design.damage)'], ['', '  var shield: num = design.shield.capacity'], ['', '  var heat: num = 0'], ['', ''], ['', '  let engines = damage.role_health(design.damage, parts, engine)'], ['', '  let hands = if player { input.stick } else { orders }'], ['', '  let speed = length(flight.velocity)'], ['', ''], ['', '  always heat in 0..1'], ['', '  always speed <= limit * 1.01'], ['', ''], ['', '  rule fly {'], ['', '    flight = flight.step(hands, design.spec, home,'], ['', '      thrust: 0.25 + 0.75 * engines, …)'], ['', '  }'], ['', ''], ['', '  rule recharge { … }'], ['', '}']]
export const LINE: Record<string, number> = { input: 14, hands: 14, fly: 20, flight: 8, speed: 15, lim: 18, hit: 9, parts: 9, eng: 13, rec: 25, sh: 10, art: 6 }

export const pos = state<Record<string, [number, number]>>(Object.fromEntries(NODES.map((n) => [n.id, [n.x, n.y] as [number, number]])))
export const size = state<Record<string, [number, number]>>({})
export const sel = state('')
export const codeBox: { el?: HTMLElement } = {}

export const hitLine = (id: string, i: number) => !!id && (LINE[id] === i || (id === 'fly' && (i === 21 || i === 22)))
export function pick(id: string) {
  sel.value = id
  codeBox.el?.querySelector(`[data-l="${LINE[id]}"]`)?.scrollIntoView({ block: 'nearest' })
}
