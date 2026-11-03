// Sample figures from the mockup.
export const ladder = [
  { name: 'Maths', note: 'pure values, 1,204', time: '1.2 s', ok: true },
  { name: 'Scripts', note: 'agent and tool flows, 96', time: '4 s', ok: true },
  { name: 'Scenarios', note: 'small sandboxes, 86', time: '0.9 s', ok: false },
  { name: 'Situations', note: 'forks of real play, 41', time: '2 s', ok: true },
  { name: 'Replays', note: 'whole runs, 12', time: '18 s', ok: true },
  { name: 'Targets', note: 'emulators, 96', time: '3 min', ok: false },
  { name: 'Bots', note: 'random play, nightly', time: '1 h', ok: true },
].map((l, i) => ({ ...l, count: ['1,204', '96', '85', '41', '12', '92', 'all'][i] }))

export const steps = [
  { title: 'Start at Earth', img: 'native-fight.jpg', tick: 'tick 0 · a91f', note: 'Scenario started in 40 µs from a clean copy.' },
  { title: 'Fly to station', img: 'native-station.jpg', tick: 'tick 180 · 22c0', note: 'Ship reached the dock ring on time.' },
  { title: 'Dock', img: 'native-dock.jpg', tick: 'tick 240 · 7e13', note: 'Market opened with fuel at 116.' },
  { title: 'Buy fuel', img: 'native-dock.jpg', tick: 'tick 241 · 7e13', note: 'Buying fuel changed the hold but not the credits.' },
]

export const tests = [
  { ok: true, name: 'dock_buys_fuel', kind: 'Scenario', time: '41 µs', pips: 'ooox', by: 'Rae' },
  { ok: true, name: 'bolt_hits_shield', kind: 'Scenario', time: '12 µs', pips: 'oooo', by: 'Art agent' },
  { ok: true, name: 'pirate_gives_up', kind: 'Scenario', time: '88 µs', pips: 'ooon', by: 'You' },
  { ok: true, name: 'heat_stays_0_to_1', kind: 'Maths', time: '3 µs', pips: 'oooo', by: 'Art agent' },
  { ok: true, name: 'nes_market_budget', kind: 'Target', time: '2.1 s', pips: 'xnnn', by: 'Target agent' },
  { ok: true, name: 'fight_over_earth', kind: 'Replay', time: '3.2 s', pips: 'oooo', by: 'You' },
].map((t, i) => ({ ...t, ok: ![0, 4].includes(i) }))

export const trail = [
  ['buy_good', 'rule'],
  ['ledger.credits', 'unchanged at tick 241'],
  ['price(fuel)', '116'],
]
