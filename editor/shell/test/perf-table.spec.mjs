// The 1M-row table reads the right rows: the file reader alone, then the table in the real shell. [private]
// The Electron half needs a build that has the kit: it uses KEEL_PERF_DIST, or dist/ if that's fresh.
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { launch } from '../../perf/launch.mjs'
import { makeRef } from '../../perf/make-ref.mjs'
import { row, log } from '../../perf/ref-rows.mjs'
import { writeTable } from '../../perf/table-format.mjs'
import { openTableFile } from '../src/kit/table-file.ts'

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'keel-table-test-'))
test.afterAll(() => fs.rmSync(tmp, { recursive: true, force: true }))

const text = (r) => [String(r.id), String(r.tick), r.x.toFixed(2), r.y.toFixed(2), r.value.toFixed(2), r.kind, r.name]

test('the reader returns the right rows at the top, middle and end of a table', () => {
  const rows = 70001 // not a multiple of any page size
  const file = path.join(tmp, 'rows.table')
  writeTable(file, rows, [
    { name: 'id', type: 'i32', fill: (f, n) => Int32Array.from({ length: n }, (_, i) => row(f + i).id) },
    { name: 'tick', type: 'i32', fill: (f, n) => Int32Array.from({ length: n }, (_, i) => row(f + i).tick) },
    { name: 'x', type: 'f32', fill: (f, n) => Float32Array.from({ length: n }, (_, i) => row(f + i).x) },
    { name: 'y', type: 'f32', fill: (f, n) => Float32Array.from({ length: n }, (_, i) => row(f + i).y) },
    { name: 'value', type: 'f64', fill: (f, n) => Float64Array.from({ length: n }, (_, i) => row(f + i).value) },
    { name: 'kind', type: 'utf8', str: (i) => row(i).kind },
    { name: 'name', type: 'utf8', str: (i) => row(i).name },
  ], 4096)
  const t = openTableFile(fs, file)
  try {
    expect(t.rows).toBe(rows)
    expect(t.columns.map((c) => c.name)).toEqual(['id', 'tick', 'x', 'y', 'value', 'kind', 'name'])
    for (const from of [0, 1, 255, 256, 35000, rows - 256, rows - 1]) {
      const got = t.read(from, 256)
      const n = Math.min(256, rows - from)
      expect(got.map((c) => c.length)).toEqual(Array(7).fill(n))
      for (let k = 0; k < n; k++) {
        const r = row(from + k)
        expect([got[0][k], got[1][k], got[2][k], got[3][k], got[4][k], got[5][k], got[6][k]]).toEqual([r.id, r.tick, r.x, r.y, r.value, r.kind, r.name])
      }
    }
    expect(t.read(rows, 10).map((c) => c.length)).toEqual(Array(7).fill(0)) // past the end
  } finally {
    t.close()
  }
})

test('the reader handles i64 and strings of any length, including empty ones', () => {
  const file = path.join(tmp, 'logs.table')
  writeTable(file, 1000, [
    { name: 'time', type: 'i64', fill: (f, n) => BigInt64Array.from({ length: n }, (_, i) => log(f + i).time) },
    { name: 'msg', type: 'utf8', str: (i) => (i % 7 === 0 ? '' : i % 11 === 0 ? 'naïve ✓ ' + log(i).msg : log(i).msg) },
  ])
  const t = openTableFile(fs, file)
  const got = t.read(990, 50)
  for (let k = 0; k < 10; k++) {
    const i = 990 + k
    expect(got[0][k]).toBe(log(i).time)
    expect(got[1][k]).toBe(i % 7 === 0 ? '' : i % 11 === 0 ? 'naïve ✓ ' + log(i).msg : log(i).msg)
  }
  expect(got[0].length).toBe(10)
  t.close()
})

test('the reader refuses a damaged file', () => {
  const file = path.join(tmp, 'bad.table')
  fs.writeFileSync(file, 'not a table\n')
  expect(() => openTableFile(fs, file)).toThrow(/damaged/)
  fs.writeFileSync(file, '{"format":"keel-table@1","rows":5,"columns":[{"name":"a","type":"i32","offset":4096,"data_offset":4096}]}\n')
  expect(() => openTableFile(fs, file).read(0, 5)).toThrow(/damaged/) // no column bytes
})

const dist = process.env.KEEL_PERF_DIST || path.join(import.meta.dirname, '..', 'dist')
const fresh = fs.existsSync(path.join(dist, 'assets')) && fs.readdirSync(path.join(dist, 'assets')).some((f) => f.startsWith('probe-'))

test.describe('in the shell', () => {
  test.skip(!fresh, 'no build with the kit at dist/ (set KEEL_PERF_DIST to one)')
  test.setTimeout(90000)
  const project = path.join(import.meta.dirname, '..', '..', 'perf', '.ref', 'ref-0.01')
  let app, page

  test.beforeAll(async () => {
    makeRef({ out: project, scale: 0.01, say: () => {} })
    app = await launch({ dist, env: { KEEL_PROJECT: project, KEEL_PERF: '1', KEEL_E0_HIDE: '1', KEEL_E0_QUIT_AFTER_READY: '0' } })
    page = await app.firstWindow()
    await page.waitForFunction(() => window.__keelPerf)
  })
  test.afterAll(() => app?.close())

  test('the table draws the right rows at the top, middle and end', async () => {
    const opened = await page.evaluate((f) => window.__keelPerf.openTable(f, 900, 500), path.join(project, '.keel/local/tables/rows.table'))
    expect(opened.rows).toBe(10000)
    for (const at of [0, 4999, 9999]) {
      const v = await page.evaluate((r) => window.__keelPerf.jump(r), at)
      expect(v.count).toBeGreaterThan(15)
      for (let k = 0; k < v.count; k++) expect(v.cells[k], `row ${v.first + k}`).toEqual(text(row(v.first + k)))
      if (at === 0) expect(v.first).toBe(0)
      if (at === 9999) expect(v.first + v.count).toBe(10000) // the last row is the last one drawn
      else expect(v.first).toBe(at)
    }
  })

  test('dragging a header border resizes a column, and the wheel moves the rows', async () => {
    await page.evaluate((f) => window.__keelPerf.openTable(f, 900, 500), path.join(project, '.keel/local/tables/rows.table'))
    const before = (await page.evaluate(() => window.__keelPerf.state())).widths[0]
    await page.mouse.move(before, 11)
    await page.mouse.down()
    await page.mouse.move(before + 50, 11, { steps: 4 })
    await page.mouse.up()
    expect((await page.evaluate(() => window.__keelPerf.state())).widths[0]).toBe(before + 50)
    await page.mouse.move(300, 200)
    await page.mouse.wheel(0, 22 * 10)
    await expect.poll(async () => (await page.evaluate(() => window.__keelPerf.state())).position.top).toBe(220)
    const v = await page.evaluate(() => window.__keelPerf.jump(10))
    expect(v.first).toBe(10)
    await page.evaluate(() => window.__keelPerf.close())
  })

  test('the Data panel shows the project table, and a labelled sample without one', async () => {
    const bar = (p) => p.evaluate(() => document.querySelector('[data-panel=Data] .vt-bar').textContent)
    expect(await bar(page)).toMatch(/rows.*10,000 rows/)
    expect(await bar(page)).not.toMatch(/sample/)
    await app.close() // two shells at once collide in the E0 main process (viewport surface), so one at a time
    app = null
    const bare = await launch({ dist, env: { KEEL_PROJECT: '', KEEL_PERF: '1', KEEL_E0_HIDE: '1', KEEL_SAMPLES: '1' } }) // the sample is for design work, never a real project
    try {
      const p = await bare.firstWindow()
      await p.waitForFunction(() => document.querySelector('[data-panel=Data] .vt-bar'))
      expect(await bar(p)).toMatch(/400 rows.*sample/)
    } finally {
      await bare.close()
    }
  })
})
