// The two calls every engine answers, so a tool or a test never asks which engine it's holding.
// C++ answers them from the program `molten step` builds. This file is the same shape for the TS engine,
// with the digest both must reach. test/protocol/ runs a slice through both and compares bytes.

export type Input =
  | { frame: number; set: string; value: unknown }
  | { frame: number; send: string; to: number; value: unknown }
  | { frame: number; spawn: string; value: unknown }
  | { frame: number; action: string; value: unknown }

export type Table = { name: string; module: string; count: number; columns: Record<string, unknown[]> }

export type Snapshot = {
  schema: 'molten-snapshot@1'
  engine: 'cpp' | 'ts'
  frame: number // Steps taken. The tick stops under a pause and the frame doesn't.
  tick: number
  seed: number
  digest: string // FNV-1a over the tick, then each table, by bits, so it doesn't turn on how numbers print.
  tables: Table[]
  lets: Record<string, Record<string, unknown>[]>
}

export interface GameEngine {
  game_snapshot(): Snapshot
  game_step(request: { ticks: number; inputs: Input[] }): Snapshot
}

// The digest walk: integers as 64 bits, reals by their bits, text with its length, booleans as one byte.
export class Digest {
  h = 0xcbf29ce484222325n
  byte(b: number) {
    this.h = ((this.h ^ BigInt(b)) * 0x100000001b3n) & 0xffffffffffffffffn
  }
  word(w: bigint | number) {
    let v = BigInt.asUintN(64, BigInt(w))
    for (let i = 0; i < 8; i += 1) {
      this.byte(Number(v & 255n))
      v >>= 8n
    }
  }
  real(x: number) {
    const bytes = new Uint8Array(new Float64Array([x]).buffer)
    for (const b of bytes) this.byte(b)
  }
  text(s: string) {
    const bytes = new TextEncoder().encode(s)
    this.word(bytes.length)
    for (const b of bytes) this.byte(b)
  }
  hex() {
    return this.h.toString(16).padStart(16, '0')
  }
}
