// The rows of ref-1m as pure functions of the row number, so any row can be recomputed without the file. [private]
// Everything derives from one integer mix. Changing any line here changes the fixture's source hash on purpose.

export const SEED = 0x6b656c31
export const KINDS = ['hull', 'engine', 'wing', 'dock', 'turret', 'cargo', 'beacon', 'shield']
export const LEVELS = ['trace', 'info', 'info', 'info', 'warn', 'error']
export const SOURCES = ['core', 'shell', 'compile', 'viewport', 'agent', 'sandbox']

/** 32-bit hash of (salt, i). */
export function mix(salt, i) {
  let h = Math.imul((SEED ^ salt) + Math.imul(i | 0, 0x9e3779b1), 0x85ebca6b)
  h ^= h >>> 13
  h = Math.imul(h, 0xc2b2ae35)
  h ^= h >>> 16
  return h >>> 0
}
const unit = (salt, i) => mix(salt, i) / 4294967296
const wide = (salt, i) => (mix(salt, i) * 2097152 + (mix(salt + 1, i) >>> 11)) / 9007199254740992

export const row = (i) => ({
  id: i,
  tick: i * 3 + (mix(1, i) & 3),
  x: Math.fround(unit(2, i) * 2000 - 1000),
  y: Math.fround(unit(3, i) * 2000 - 1000),
  value: wide(4, i) * 1e6,
  kind: KINDS[mix(6, i) & 7],
  name: `${KINDS[mix(6, i) & 7]}-${i.toString(36).padStart(5, '0')}-${(mix(7, i) & 0xffff).toString(16).padStart(4, '0')}`,
})

export const log = (i) => ({
  time: 1700000000000n + BigInt(i) * 37n + BigInt(mix(11, i) & 31),
  level: LEVELS[mix(12, i) % LEVELS.length],
  source: SOURCES[mix(13, i) % SOURCES.length],
  msg: `${SOURCES[mix(13, i) % SOURCES.length]}: applied op ${mix(14, i) % 100000} to ${KINDS[mix(15, i) & 7]}-${(mix(16, i) % 5000).toString(36)} in ${(mix(17, i) % 900) / 10} ms`,
})

export const COLS = 100
export const node = (i) => ({
  id: i,
  x: Math.fround((i % COLS) * 240 + (unit(21, i) - 0.5) * 80),
  y: Math.fround(Math.floor(i / COLS) * 130 + (unit(22, i) - 0.5) * 40),
  w: Math.fround(150 + (mix(23, i) & 31)),
  h: Math.fround(48 + (mix(24, i) & 15)),
  kind: KINDS[mix(25, i) & 7],
  title: `${KINDS[mix(25, i) & 7]} ${i}`,
})
/** The edges leaving node i, as target node numbers. */
export function edgesFrom(i, nodes) {
  const out = []
  if ((i + 1) % COLS && i + 1 < nodes) out.push(i + 1)
  if (i + COLS < nodes && (mix(26, i) & 3)) out.push(i + COLS)
  return out
}

export const seed = (i) => ({
  index: i,
  seed: mix(31, i) | 0,
  name: `seed-${String(i).padStart(2, '0')}`,
  digest: mix(32, i).toString(16).padStart(8, '0') + mix(33, i).toString(16).padStart(8, '0'),
})

/** One timeline span in 8 bytes: start tick (i32, nondecreasing) and lane (6 bits) with duration (16 bits). */
export const span = (i) => ({ start: i * 21 + (mix(41, i) & 15), laneDur: ((mix(42, i) & 63) << 16) | (mix(43, i) & 0xffff) })
