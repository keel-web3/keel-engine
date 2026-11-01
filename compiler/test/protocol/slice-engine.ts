// slice.mol by hand, in TS, answering protocol/game.ts.
import { Digest, type GameEngine, type Input, type Snapshot } from '../../protocol/game.ts'

type Row = { id: number; rate: number; n: number; hits: number }

export class SliceEngine implements GameEngine {
  rows: Row[] = []
  queue: { to: number; by: number }[] = []
  tick = 0
  frame = 0
  seed: number
  constructor(seed: number) {
    this.seed = seed
    this.rows.push({ id: 1, rate: 0.1, n: 0, hits: 0 }, { id: 2, rate: 0.3, n: 0, hits: 0 })
  }
  apply(input: Input) {
    if ('send' in input) this.queue.push({ to: input.to, by: (input.value as { by: number }).by })
    if ('spawn' in input) {
      const v = input.value as { id: number; rate: number }
      this.rows.push({ id: v.id, rate: v.rate, n: 0, hits: 0 })
    }
  }
  one() {
    const landing = this.queue
    this.queue = []
    landing.sort((a, b) => a.to - b.to)
    for (const m of landing) {
      for (const r of this.rows) if (r.id === m.to) r.hits += m.by
    }
    for (const r of this.rows) r.n += r.rate
    this.tick += 1
    this.frame += 1
  }
  game_snapshot(): Snapshot {
    const c = (name: keyof Row) => this.rows.map((r) => r[name])
    const d = new Digest()
    d.word(this.tick)
    d.text('Count')
    d.word(this.rows.length)
    for (const [name, real] of [['id', false], ['rate', true], ['n', true], ['hits', false]] as const) {
      d.text(name)
      d.word(this.rows.length)
      for (const v of c(name)) real ? d.real(v) : d.word(v)
    }
    d.text('game')
    d.word(1)
    d.text('seed')
    d.word(1)
    d.word(this.seed)
    return {
      schema: 'molten-snapshot@1', engine: 'ts', frame: this.frame, tick: this.tick, seed: this.seed, digest: d.hex(),
      tables: [
        { name: 'Count', module: 'fixture', count: this.rows.length, columns: { id: c('id'), rate: c('rate'), n: c('n'), hits: c('hits') } },
        { name: 'game', module: 'fixture', count: 1, columns: { seed: [this.seed] } },
      ],
      lets: { Count: this.rows.map((r) => ({ twice: r.n * 2 })) },
    }
  }
  game_step(request: { ticks: number; inputs: Input[] }): Snapshot {
    for (let k = 0; k < request.ticks; k += 1) {
      for (const i of request.inputs) if (i.frame === this.frame) this.apply(i)
      this.one()
    }
    return this.game_snapshot()
  }
}
