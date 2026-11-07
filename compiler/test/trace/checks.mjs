// The Flow trace (E5, keel-flow-trace@1): a play build's rules report what ran, the values on `molten graph`'s edges and
// the events that fired, through the host's `trace` lines, and the game plays the same with it on or off. run.mjs calls this
// with its check(); each part says what it proves. The desktop host's own lines are proven on the real App (E5's evidence);
// these drive the suite's stand-in host, which answers them with the same editor_trace.hpp.
import { spawnSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'

export default async function trace({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'trace')
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (text) => { try { return JSON.parse(text) } catch { return null } }
  const desk = resolve(compiler, '../native/platform/desktop/src')
  const entry = join(root, 'game.mol')
  copyFileSync(join(here, 'trace/game.mol'), entry)
  const graph = json(run('graph', entry, '--json').stdout)
  const nodeIds = new Set((graph?.nodes ?? []).map((n) => n.id))
  const edgeIds = new Set((graph?.edges ?? []).map((e) => e.id))

  // --- The graph names every edge, and has a revision the trace repeats. ---
  check('trace: molten graph gives each edge an id, all different, and a revision', graph?.edges?.length > 0 && edgeIds.size === graph.edges.length && graph.edges.every((e) => e.id === `${e.from} -[${e.type}${e.field ? ' ' + e.field + (e.value ? '=' + e.value : '') : e.event ? ' ' + e.event : ''}]-> ${e.to}`) && /^[0-9a-f]{64}$/.test(graph.revision), JSON.stringify(graph?.edges?.slice(0, 3)))

  // --- A shipping build has none of it; a play build has the recorder, off. ---
  const ship = run('build', '--target', 'cpp', entry, '-o', join(root, 'ship'), '--json')
  const shipText = existsSync(join(root, 'ship')) ? readdirSync(join(root, 'ship')).map((f) => readFileSync(join(root, 'ship', f), 'utf8')).join('\n') : ''
  check('trace: a shipping build has no trace in it', ship.status === 0 && !shipText.includes('mol_trace') && !existsSync(join(root, 'ship/molten_trace.hpp')), ship.stdout + ship.stderr)
  const play = join(root, 'play')
  const built = run('build', '--target', 'cpp', '--play', entry, '-o', play, '--json')
  const link = existsSync(join(play, 'molten_trace_link.hpp')) ? readFileSync(join(play, 'molten_trace_link.hpp'), 'utf8') : ''
  check('trace: a play build carries the recorder, and the graph it names is molten graph\'s', built.status === 0 && existsSync(join(play, 'molten_trace.hpp')) && link.includes(graph?.revision) && readFileSync(join(play, 'game.cpp'), 'utf8').includes('#include "molten_trace_link.hpp"'), built.stdout + built.stderr)
  copyFileSync(join(here, 'tunables/link_host.cpp'), join(play, 'link_host.cpp'))
  const cc = spawnSync('clang++', ['-std=c++20', '-O1', '-ffp-contract=off', '-w', '-I.', '-I' + desk, 'link_host.cpp', '-o', 'host'], { encoding: 'utf8', cwd: play })
  check('trace: the stand-in host compiles with it', cc.status === 0, cc.stderr.slice(0, 800))
  const drive = (lines) => spawnSync(join(play, 'host'), [], { encoding: 'utf8', cwd: play, input: lines.join('\n') + '\n', env }).stdout.trim().split('\n')
  const replies = (said) => said.filter((l) => l.startsWith('trace ')).map((l) => json(l.slice(6)))

  // --- Subscribe, play, poll: increasing ticks, each sample in order, by graph ids, with the App and world on each. ---
  const said = drive(['trace', 'trace on', 'n 12', 'trace poll', 'objects', 'trace off', 'trace poll'])
  const [status, on, poll, off, after] = replies(said)
  const samples = poll?.samples ?? []
  check('trace: off until asked, and a play build says it has one', status?.reply === 'status' && status.ok === true && status.subscription === null && status.supported === true && status.schema === 'keel-flow-trace@1', JSON.stringify(status))
  check('trace: on gives a subscription, the graph\'s revision and source, and its bounds', on?.ok === true && on.subscription === 1 && on.graph?.revision === graph?.revision && /^[0-9a-f]{64}$/.test(on.graph?.source) && on.limits?.samples === 240 && /^[0-9a-f]{32}$/.test(on.app) && on.world === status.world, JSON.stringify(on))
  check('trace: every reply has the App and its world', [status, on, poll, off].every((r) => r?.app === on?.app && r.world === on.world && typeof r.frame === 'number' && typeof r.tick === 'number'), JSON.stringify([status, on, poll, off].map((r) => [r?.app, r?.world])))
  check('trace: twelve ticks are twelve samples, in order, each naming the tick it made', samples.length === 12 && samples.every((s, i) => s.seq === i + 1 && s.frame === i + 1 && s.tick === i + 1 && s.stepFrom === i && s.stepped === true) && poll.dropped === 0 && poll.waiting === 0 && poll.firstSeq === 1 && poll.lastSeq === 12, JSON.stringify(samples.map((s) => [s.seq, s.frame, s.tick])))
  check('trace: every node and edge it names is molten graph\'s', samples.length > 0 && samples.every((s) => s.nodes.every((n) => nodeIds.has(n.id)) && s.edges.every((e) => edgeIds.has(e.id)) && s.values.every((v) => edgeIds.has(v.edge)) && s.events.every((e) => nodeIds.has(e.node))), JSON.stringify(samples[5]?.nodes))
  const at = (tick) => samples.find((s) => s.tick === tick)
  const node = (s, id) => s?.nodes.find((n) => n.id === id)
  const value = (s, edge, object) => s?.values.find((v) => v.edge === edge && v.object === object)
  check('trace: a rule that ran says so for each row, and one checked but not run says that', node(at(3), 'Beacon.rule.tick')?.runs === 2 && JSON.stringify(node(at(3), 'Beacon.rule.tick').objects) === '["Beacon#1","Beacon#2"]' && node(at(3), 'Beacon.rule.darken')?.checks === 2 && node(at(3), 'Beacon.rule.darken').runs === 0, JSON.stringify(at(3)?.nodes))
  const steady = value(at(6), 'Beacon.rule.tick -[writes steady]-> Beacon', 'Beacon#1')
  check('trace: a rule that writes the value already there still shows as run, the write marked same', node(at(6), 'Beacon.rule.tick')?.runs === 3 && steady?.type === 'writes' && steady.value === true && steady.was === true && steady.same === true && steady.valueType === 'bool', JSON.stringify(steady))
  const age = value(at(6), 'Beacon.rule.tick -[writes age]-> Beacon', 'Beacon#1')
  check('trace: a write\'s typed value, and what it was', age?.value === 5 && age.was === 4 && age.same === false && age.valueType === 'i64', JSON.stringify(age))
  const read = value(at(6), 'Beacon.rule.light -[reads age]-> Beacon', 'Beacon#2')
  check('trace: a read\'s value, as the row read it', read?.type === 'reads' && read.value === 4 && read.known === true && read.valueType === 'i64', JSON.stringify(read))
  const lit = value(at(5), 'Beacon.rule.light -[transition mode=lit]-> Beacon.rule.darken', 'Beacon#1')
  check('trace: a transition taken, with the value it took', lit?.type === 'transition' && lit.value === 'lit' && lit.valueType === 'Mode', JSON.stringify(lit))
  const sent = value(at(5), 'Beacon.rule.darken -[sends ping]-> Beacon.on.ping', 'Beacon#1')
  const fired = at(6)?.events.find((e) => e.node === 'Beacon.on.ping')
  check('trace: a send this tick, with its event, fires its `on` on the next', sent?.type === 'sends' && JSON.stringify(sent.value) === '{"by":1}' && fired?.event === 'ping' && fired.object === 'Beacon#1' && JSON.stringify(fired.value) === '{"by":1}' && node(at(6), 'Beacon.on.ping')?.runs === 1 && !at(5)?.events.length, JSON.stringify([sent, fired]))
  const spawned = value(at(1), 'sky.rule.make -[spawns]-> Beacon', 'sky')
  check('trace: a value it can\'t know says unknown, and why', spawned?.known === false && spawned.value === null && typeof spawned.why === 'string', JSON.stringify(spawned))
  const objects = json(said.find((l) => l.startsWith('objects ')).slice(8).replace(/^\{"frame": 0, /, '{'))
  const scene = new Map(objects.objects.map((o) => [o.id, o]))
  check('trace: its objects are the Scene\'s, by id, kind, key and row', at(12)?.objects.length === 4 && at(12).objects.every((o) => scene.get(o.id)?.kind === o.kind && scene.get(o.id).row === o.row && (o.key === null || scene.get(o.id).values.id?.value === o.key)), JSON.stringify([at(12)?.objects, [...scene.keys()]]))
  check('trace: what it can\'t report is named up front', Array.isArray(on?.graph?.untracedNodes) && on.graph.untracedNodes.length === 0 && on.graph.unobservedEdges.includes('Beacon.rule.tick -[reads steady]-> Beacon'), JSON.stringify(on?.graph))
  check('trace: off ends it, and a poll after is refused', off?.ok === true && off.ended === 'unsubscribed' && after?.ok === false && after.subscription === null, JSON.stringify([off, after]))

  // --- An action the host calls between ticks goes with the next tick's sample. ---
  const acted = replies(drive(['trace on', 'n 2', 'act sky.hush', 'n 1', 'trace poll']))[1]?.samples ?? []
  check('trace: an action between ticks is in the sample of the tick after', acted.length === 3 && node(acted[2], 'sky.action.hush')?.runs === 1 && value(acted[2], 'sky.action.hush -[writes ticks]-> sky', 'sky')?.value === 0 && acted[2].tick === 3, JSON.stringify(acted.map((s) => s.nodes.map((n) => n.id))))

  // --- Bounded: the oldest go past its samples, counted; a sample keeps its bounds, counting the rest. ---
  const [, small] = replies(drive(['trace on {"samples": 5, "rows": 1, "values": 2, "events": 0}', 'n 20', 'trace poll']))
  check('trace: past its samples the oldest go, and say how many', small?.samples?.length === 5 && small.dropped === 15 && small.firstSeq === 16 && small.lastSeq === 20 && small.samples[0].tick === 16, JSON.stringify([small?.dropped, small?.firstSeq]))
  const last = small?.samples?.at(-1)
  check('trace: a full sample counts what it doesn\'t list', last?.values.length === 2 && last.more.values > 0 && node(last, 'Beacon.rule.tick')?.runs === 3 && node(last, 'Beacon.rule.tick').objects.length === 1 && node(last, 'Beacon.rule.tick').moreObjects === 2 && last.edges.find((e) => e.id === 'Beacon.rule.tick -[writes age]-> Beacon')?.count === 3, JSON.stringify(last))
  const paged = replies(drive(['trace on', 'n 7', 'trace poll {"max": 3}', 'trace poll {"max": 3}', 'trace poll']))
  check('trace: a poll takes at most max, and the rest wait', paged[1]?.samples.length === 3 && paged[1].waiting === 4 && paged[2]?.firstSeq === 4 && paged[3]?.samples.length === 1 && paged[3].lastSeq === 7, JSON.stringify(paged.map((p) => [p?.firstSeq, p?.lastSeq, p?.waiting])))
  const refused = replies(drive(['trace on {"samples": 0}', 'trace on {"fast": true}', 'trace on [1]', 'trace poll', 'trace on', 'trace poll {"max": 0}', 'trace sideways']))
  check('trace: bad options are refused, and leave it as it was', refused[0]?.ok === false && /samples is a whole number/.test(refused[0].why) && refused[1]?.ok === false && /no option fast/.test(refused[1].why) && refused[2]?.ok === false && refused[3]?.ok === false && refused[4]?.ok === true && refused[5]?.ok === false && refused[6]?.ok === false, JSON.stringify(refused))

  // --- A new world ends it: replies name the new world, and a poll for the old one is refused as stale. ---
  const swap = drive(['trace on', 'n 3', 'seed 9', 'trace poll', 'trace on', 'n 2', 'trace poll {"world": 1}', 'trace poll {"subscription": 1}', 'trace poll {"app": "0000"}'])
  const sr = replies(swap)
  const ended = sr.find((r) => r?.reply === 'ended')
  check('trace: a new world ends the subscription, naming the old world', ended?.subscription === 1 && ended.world === 1 && /replaced: a fresh start/.test(ended.ended) && ended.newWorld === 2 && swap.indexOf(swap.find((l) => l.startsWith('Seeded 9'))) < swap.findIndex((l) => l.includes('"reply":"ended"')), swap.join('\n').slice(0, 1200))
  const fresh = sr.filter((r) => r?.reply === 'poll')
  check('trace: nothing of the old world is given after, and the next subscription is the new world\'s', fresh[0]?.ok === false && fresh[0].world === 2 && sr.find((r) => r?.reply === 'on' && r.subscription === 2)?.world === 2, JSON.stringify(fresh[0]))
  check('trace: a poll for a replaced world, an ended subscription or another App is refused as stale', fresh[1]?.ok === false && /stale: world 1/.test(fresh[1].why) && fresh[2]?.ok === false && /stale: subscription 1/.test(fresh[2].why) && fresh[3]?.ok === false && /another run of the App/.test(fresh[3].why), JSON.stringify(fresh.slice(1)))
  const g0 = replies(drive(['record on', 'trace on', 'n 4', 'g 0', 'trace poll']))
  check('trace: going back to tick 0 is a new world too', g0.find((r) => r?.reply === 'ended')?.world === 1 && g0.at(-1)?.ok === false && g0.at(-1).world === 2, JSON.stringify(g0))

  // --- One tick at a time: each poll after a step has that tick's sample, and nothing moves without one. ---
  const steps = replies(drive(['n 10', 'trace on', 'trace poll', 'n 1', 'trace poll', 'trace poll', 'n 1', 'trace poll']))
  check('trace: no tick, no sample; one step, one sample, naming its tick', steps[1]?.samples.length === 0 && steps[1].frame === 10 && steps[2]?.samples.length === 1 && steps[2].samples[0].frame === 11 && steps[2].frame === 11 && steps[3]?.samples.length === 0 && steps[4]?.samples[0]?.tick === 12, JSON.stringify(steps.map((s) => [s?.frame, s?.samples?.map((x) => x.tick)])))

  // --- It only reads: the game plays the same with it on, off, and as molten replay plays it. ---
  const digest = (lines) => drive(lines).filter((l) => l.startsWith('tick ')).map((l) => l.split(' ').slice(1).join(' '))
  const plain = digest(['n 300', 'd'])
  const traced = digest(['trace on {"values": 8192, "rows": 1024}', 'n 150', 'trace poll {"max": 3600}', 'n 150', 'd'])
  writeFileSync(join(root, 'run.replay.json'), JSON.stringify({ schema: 'molten-replay@1', entry: 'game.mol', seed: 1, frames: 300, inputs: [] }))
  const replayed = json(run('replay', join(root, 'run.replay.json'), '--json').stdout)?.digest
  check('trace: the game plays the same with the trace on, off, and in molten replay', plain[0] !== undefined && plain[0] === traced[0] && plain[0] === `300 ${replayed}`, JSON.stringify([plain, traced, replayed]))
}
