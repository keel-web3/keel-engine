// The proofs that run the same in Node and in a page: terrain, flight and the maths sweep over lowered TS.

export function terrain(T) {
  let digest = 0xcbf29ce484222325n
  let r = 12345
  const bits = new DataView(new ArrayBuffer(8))
  const next = () => { r = (Math.imul(r, 1664525) + 1013904223) >>> 0; return (r >>> 8) / 16777216 * 2 - 1 }
  for (let i = 0; i < 20000; i += 1) {
    const x = next(), y = next(), z = next(), l = Math.sqrt(x * x + y * y + z * z)
    bits.setFloat64(0, T.space_terrain$height_at({ x: x / l, y: y / l, z: z / l }, 6371000, r))
    digest = BigInt.asUintN(64, (digest ^ bits.getBigUint64(0)) * 0x100000001b3n)
  }
  return digest.toString(16).padStart(16, '0')
}

export function flight(F, world, data, Digest) {
  const d = new Digest()
  const real = (x) => d.real(x)
  const int = (x) => d.word(BigInt(Number(x)))
  const v3 = (a) => ({ x: a[0], y: a[1], z: a[2] })
  const bodies = world.bodies.map((b) => ({ at: v3(b.at), radius: b.radius }))
  while (bodies.length < 16) bodies.push({ at: { x: 0, y: 0, z: 0 }, radius: 0 })
  const home = { gm: world.gm, radius: world.radius, land: world.land, count: world.bodies.length, bodies }
  const rows = world.rows.map((row) => {
    const s = row.spec
    const spec = { forward: s.forward, reverse: s.reverse, lateral: s.lateral, vertical: s.vertical, rate: v3(s.rate), spin: v3(s.spin), ground_speed: s.groundSpeed, top_speed: s.topSpeed, clearance: s.clearance }
    const q = row.attitude
    return { team: row.team, spec, f: F.space_flight$placed(F.space_flight$position_at(v3(row.at)), v3(row.velocity), { x: q[0], y: q[1], z: q[2], w: q[3] }, row.threshold, row.speed, spec, home, Infinity) }
  })
  for (let t = 0; t < world.ticks; t += 1) {
    const worlds = rows.map((r) => r.f.at)
    const next = rows.map((row, n) => {
      const base = (t * rows.length + n) * world.columns
      const hands = { pitch: data[base], yaw: data[base + 1], roll: data[base + 2], surge: data[base + 3], sway: data[base + 4], heave: data[base + 5], throttle: data[base + 6], assist: data[base + 7] !== 0, cruise: data[base + 8] !== 0 }
      const lock = rows.some((other, k) => {
        if (other.team === row.team) return false
        const x = worlds[k].x - worlds[n].x, y = worlds[k].y - worlds[n].y, z = worlds[k].z - worlds[n].z
        return x * x + y * y + z * z < 15000 * 15000
      })
      return F.space_flight$step(row.f, hands, row.spec, home, 0.25 + 0.75 * data[base + 9], 0.4 + 0.6 * data[base + 10], lock ? 600 : Infinity, true)
    })
    rows.forEach((row, n) => {
      const f = next[n], o = f.origin, sectors = [o.at.sx, o.at.sy, o.at.sz]
      for (const [i, k] of ['x', 'y', 'z'].entries()) { int(sectors[i]); real(o.at.l[k]); real(o.velocity[k]); real(f.offset[k]); real(f.drift[k]); real(f.spin[k]) }
      for (const k of 'xyzw') real(f.attitude[k])
      real(f.altitude); real(f.limit); real(f.impact); int(f.cruising ? 1 : 0); int(f.grounded ? 1 : 0)
      row.f = { ...f, impact: 0 }
      const v = F.space_flight$view(row.f, 0.25), s = [v.at.sx, v.at.sy, v.at.sz]
      for (const [i, k] of ['x', 'y', 'z'].entries()) { int(s[i]); real(v.at.l[k]); real(v.velocity[k]) }
      for (const k of 'xyzw') real(v.attitude[k])
    })
  }
  return d.hex()
}

export function sweep(T, Digest) {
  const cell = new DataView(new ArrayBuffer(8))
  let seed = 0
  const u32 = () => (seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0)
  const unit = () => u32() / 4294967296
  const special = [0, -0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.49999999999999994, -0.49999999999999994, 4503599627370495.5, 4503599627370496, 9007199254740992, 5e-324, -5e-324, 2.2250738585072014e-308, 1e-310, 1e-300, 1, -1, 1e15]
  const wild = () => {
    const lo = u32(), hi = u32()
    cell.setUint32(0, lo, true); cell.setUint32(4, hi, true)
    const x = cell.getFloat64(0, true)
    return Number.isFinite(x) ? x : unit()
  }
  const scale = (n) => 2 ** n
  const any = (i) => (i < special.length ? special[i] : i & 1 ? wild() : (unit() * 2 - 1) * scale(u32() % 40))
  const angle = (i) => (i < special.length && Math.abs(special[i]) < 800000 ? special[i] : (unit() * 2 - 1) * scale(u32() % 20))
  const within = (bits) => (unit() * 2 - 1) * scale(u32() % bits)
  const real = (d, x) => (Number.isNaN(x) ? d.word(0x7ff8000000000000n) : d.real(x))
  const out = {}
  const line = (name, each) => {
    const d = new Digest()
    seed = 20261101
    for (let i = 0; i < 200000; i += 1) each(d, i)
    out[name] = d.hex()
  }
  const f = (name) => T['maths$' + name]
  const signed = (d, x) => d.word(BigInt(x))
  line('sine', (d, i) => real(d, f('sine')(angle(i))))
  line('cosine', (d, i) => real(d, f('cosine')(angle(i))))
  line('mul_add', (d) => { const a = 1 + unit(), b = 1 + unit(), c = (unit() - 0.5) * 8; real(d, f('mul_add')(a, b, c)) })
  line('mul_sub', (d, i) => { const a = any(i), b = any(i), c = any(i); real(d, f('mul_sub')(a, b, c)) })
  line('single_mul_add', (d) => { const a = Math.fround(unit() * 4), b = Math.fround(unit() * 4), c = Math.fround(unit() - 0.5); real(d, f('single_mul_add')(a, b, c)) })
  line('rounded', (d, i) => real(d, f('rounded')(any(i))))
  line('floored', (d, i) => real(d, f('floored')(any(i))))
  line('ceiled', (d, i) => real(d, f('ceiled')(any(i))))
  line('rooted', (d, i) => real(d, f('rooted')(any(i))))
  line('cut32', (d) => signed(d, f('cut32')(within(31))))
  line('cut64', (d) => d.word(f('cut64')(within(63))))
  line('wrapped', (d) => { const x = u32() | 0, n = 1 + u32() % 1000; signed(d, f('wrapped')(x, n)) })
  line('mixed', (d, i) => { const a = any(i), b = any(i), t = unit(); real(d, f('mixed')(a, b, t)) })
  line('sine8', (d) => signed(d, f('sine8')(u32() >>> 24)))
  line('fixed_mul', (d) => { const a = (u32() >>> 16) << 16 >> 16, b = (u32() >>> 16) << 16 >> 16; signed(d, f('fixed_mul')(a, b)) })
  line('int_mul', (d) => { const a = u32() | 0, b = u32() | 0; signed(d, f('int_mul')(a, b)) })
  line('uint_mul', (d) => { const a = u32(), b = u32(); signed(d, f('uint_mul')(a, b)) })
  line('long_mul', (d) => { const a = BigInt(u32()), b = BigInt(u32()), c = BigInt(u32()), e = BigInt(u32()); d.word(f('long_mul')(BigInt.asIntN(64, a | (b << 32n)), BigInt.asIntN(64, c | (e << 32n)))) })
  line('shifted', (d) => { const a = u32(), n = u32() % 32; signed(d, f('shifted')(a, n)) })
  return out
}

// The vectors and every check of a lowered file, through its own report.
export function vectors(T, M) {
  const report = new M.Report()
  T.check_all(report)
  return { checks: report.checks, failures: report.failures, text: report.text }
}
