// Sample target results and survival rules, copied from the mockup. Budgets are measured results from the target gates.
export const frames = [90, 340, 540]
export type Target = { name: string; key: string; line: string; fill: number; verdict: string; tone: '' | 'b' | 'w' | 'n'; emu: string; art: 1 | 2 | 3 }
export const targets: Target[] = [
  { name: 'Game Boy Color', key: 'gb', line: '135 of 154 lines', fill: 135 / 154, verdict: 'Pass', tone: '', emu: 'SameBoy', art: 1 },
  { name: 'Game Boy', key: 'gb', line: '274 of 154 lines', fill: 1, verdict: 'Over budget', tone: 'b', emu: 'SameBoy', art: 1 },
  { name: 'NES', key: 'nes', line: 'No idle time left', fill: 1, verdict: 'Over budget', tone: 'b', emu: 'ares', art: 1 },
  { name: 'Master System', key: 'sms', line: 'No idle time left', fill: 1, verdict: 'Over budget', tone: 'b', emu: 'ares', art: 1 },
  { name: 'Game Gear', key: 'gg', line: 'No idle time left', fill: 1, verdict: 'Over budget', tone: 'b', emu: 'ares', art: 1 },
  { name: 'GBA', key: 'gba', line: '8 of 228 lines', fill: 8 / 228, verdict: 'Pass', tone: '', emu: 'mGBA', art: 2 },
  { name: 'Mega Drive', key: 'md', line: '77 of 262 lines', fill: 77 / 262, verdict: 'Pass', tone: '', emu: 'ares', art: 2 },
  { name: 'SNES', key: 'snes', line: '257 of 262 lines', fill: 257 / 262, verdict: 'Pass, 5 lines spare', tone: 'w', emu: 'ares', art: 2 },
  { name: 'PS1', key: 'ps1', line: 'Early 3D', fill: 0, verdict: 'No gate shown', tone: 'n', emu: '', art: 3 },
  { name: 'N64', key: 'n64', line: 'Early 3D', fill: 0, verdict: 'No gate shown', tone: 'n', emu: '', art: 3 },
  { name: 'DS', key: 'ds', line: 'Early 3D', fill: 0, verdict: 'No gate shown', tone: 'n', emu: '', art: 3 },
]
export const frameFile = (t: Target, f: number) =>
  t.art === 1 ? `target-${t.key}-${f}.png` : t.art === 2 ? `${t.key}-${f === 540 ? 540 : 330}.png` : `${t.key}.png`

export const columns = ['NES', 'GB', 'SNES', 'N64', 'Native']
export const label: Record<string, string> = { K: 'keep', L: 'lower', D: 'drop', O: 'own' }
export type Row = { tier: string } | { piece: string; marks: string; why: string }
export const rows: Row[] = [
  { tier: 'core' },
  { piece: 'Ship.fly', marks: 'KKKKK', why: "Tagged core. If it can't fit, the build stops with an error. It never drops quietly." },
  { piece: 'Fire and hits', marks: 'KKKKK', why: 'Tagged core, so it is the same in every build. Replays must match.' },
  { piece: 'Dock and trade', marks: 'KKKKK', why: 'The rules stay. Each target draws its own screen.' },
  { tier: 'feature' },
  { piece: 'Pirate patrols', marks: 'LLKKK', why: 'Small targets keep 3 pirates at once. The rule is the same, the count is lower.' },
  { piece: 'Market goods', marks: 'LLKKK', why: '9 goods on large targets, 4 on the smallest. An agent can change the pick.' },
  { piece: 'Heat and glow', marks: 'DDKKK', why: 'The rule stays where it fits. NES and Game Boy drop the glow.' },
  { tier: 'detail' },
  { piece: 'Earth surface', marks: 'OOOKK', why: 'Each small target draws its own Earth. Own art, same place in the game.' },
  { piece: 'Station inside', marks: 'DDDLK', why: 'Only on 3D targets. Lower detail on N64.' },
  { piece: 'Sound', marks: 'OOOOK', why: 'Own music for each sound chip.' },
]
