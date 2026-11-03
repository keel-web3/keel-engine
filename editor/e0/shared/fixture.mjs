// One scene, one timeline, one tree, so both shells show the same thing. [private]
// The Qt shell reads the JSON that write-fixture.mjs makes from this.
export const objects = [
  { id: 'hull', name: 'Hull', x: 0.5, y: 0.5, w: 0.3, h: 0.12, rot: 0, color: '#8d9bff', visible: true, part: 'ship(seed: 7).hull', material: 'Plate' },
  { id: 'cockpit', name: 'Cockpit', x: 0.55, y: 0.47, w: 0.07, h: 0.05, rot: 0, color: '#f2f3f5', visible: true, part: 'ship(seed: 7).cockpit', material: 'Glass' },
  { id: 'wing_l', name: 'Left wing', x: 0.46, y: 0.36, w: 0.16, h: 0.05, rot: -18, color: '#4553e6', visible: true, part: 'ship(seed: 7).wing[0]', material: 'Plate' },
  { id: 'wing_r', name: 'Right wing', x: 0.46, y: 0.64, w: 0.16, h: 0.05, rot: 18, color: '#4553e6', visible: true, part: 'ship(seed: 7).wing[1]', material: 'Plate' },
  { id: 'engine_l', name: 'Left engine', x: 0.34, y: 0.46, w: 0.05, h: 0.04, rot: 0, color: '#ff704d', visible: true, part: 'ship(seed: 7).engine[0]', material: 'Glow' },
  { id: 'engine_r', name: 'Right engine', x: 0.34, y: 0.54, w: 0.05, h: 0.04, rot: 0, color: '#ff704d', visible: true, part: 'ship(seed: 7).engine[1]', material: 'Glow' },
  { id: 'gun_0', name: 'Gun', x: 0.67, y: 0.5, w: 0.06, h: 0.015, rot: 0, color: '#ffd479', visible: true, part: 'ship(seed: 7).gun[0]', material: 'Plate' },
  { id: 'beacon', name: 'Beacon', x: 0.8, y: 0.2, w: 0.03, h: 0.03, rot: 45, color: '#ff5f79', visible: true, part: 'station.beacon', material: 'Glow' },
]

export const materials = ['Plate', 'Glass', 'Glow']

export const tracks = [
  { name: 'You', spans: [[4, 11], [38, 44]] },
  { name: 'Agent: hull', spans: [[8, 26], [52, 71]] },
  { name: 'Agent: tests', spans: [[28, 36], [74, 92]] },
  { name: 'Build', spans: [[0, 3], [37, 39], [72, 73]] },
]

/** 100,000 rows, depth 0 to 2, from one formula so it needs no data file. */
export const treeRow = (i) => {
  if (i < objects.length) return { depth: 1, name: objects[i].name, id: objects[i].id }
  const n = i - objects.length
  if (n % 100 === 0) return { depth: 0, name: `Group ${n / 100}`, id: null }
  return { depth: 1 + (n % 7 === 0 ? 1 : 0), name: `Piece ${n}`, id: null }
}
export const treeRows = 100000
