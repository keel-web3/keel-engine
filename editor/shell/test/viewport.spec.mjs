// The real viewport: Molten's geometry through keel_gpu, picked by clicking. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { core, launch, newProject, quit } from './launch.mjs'

let app, page, p
const vp = (msg) => page.evaluate((m) => window.require('electron').ipcRenderer.invoke('vp', m), msg)
const ready = () => expect.poll(async () => (await vp({ cmd: 'stats.get' })).objects, { timeout: 30000 }).toBe(4) // a new build's first start waits on the system's check of it

test.beforeAll(async () => {
  p = newProject()
  ;({ app, page } = await launch(p))
  await ready()
})
test.afterAll(() => quit(app))

test('a click on the ship gives its real path', async () => {
  await expect.poll(async () => (await vp({ cmd: 'stats.get' })).frame).toBeGreaterThan(3)
  const shot = path.join(os.tmpdir(), `keel-vp-${process.pid}.png`)
  await vp({ cmd: 'capture.frame', path: shot })
  await expect.poll(() => fs.existsSync(shot) && fs.statSync(shot).size).toBeGreaterThan(1000)
  fs.copyFileSync(shot, process.env.KEEL_VP_SHOT || shot)
  const hit = await vp({ cmd: 'pick', x: 0.5, y: 0.5 })
  expect(hit.hit).toBe(true)
  expect(hit.id).toBe('ship')
  expect(hit.path).toMatch(/^ship\(role: fighter, seed: 7\)\.[a-z]/)
  const miss = await vp({ cmd: 'pick', x: 0.02, y: 0.02 })
  expect(miss.hit).toBe(false)
})

test('every part the camera can see gives a real path', async () => {
  const rows = JSON.parse(fs.readFileSync(path.join(p.project, 'baked', 'ship-role-fighter-seed-7-.json'), 'utf8')).parts.map((r) => r.path)
  const seen = new Set()
  for (let y = 0.2; y < 0.8; y += 0.03) for (let x = 0.2; x < 0.8; x += 0.03) {
    const r = await vp({ cmd: 'pick', x, y })
    if (!r.hit) continue
    const part = r.path.slice(r.path.indexOf(').') + 2)
    expect(rows).toContain(part)
    if (r.id === 'ship') seen.add(part)
  }
  console.log(`parts found ${[...seen].length} of ${rows.length}`)
  expect(seen.size).toBeGreaterThan(5)
})

test('a click selects in the shell, and every pick lands fast', async () => {
  await vp({ cmd: 'input.click', x: 0.5, y: 0.5 })
  await expect(page.locator('.vp .stat').last()).toContainText('ship(role: fighter, seed: 7)')
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).selected).toBe('ship')
  const times = []
  for (let i = 0; i < 40; i++) times.push((await vp({ cmd: 'pick', x: 0.3 + i * 0.01, y: 0.5 })).ms)
  times.sort((a, b) => a - b)
  console.log(`pick ms p50 ${times[20]} worst ${times[39]}`)
  expect(times[20]).toBeLessThan(40) // landing within two frames
})

test('dragging a handle moves the thing, as an edit that undoes', async () => {
  const pos = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'ship')
  const start = await pos()
  // The blue, red and green handles leave the middle; find one by trying the picture's own centre of the ship.
  const send = (kind, x, y) => vp({ cmd: 'input.send', kind, x, y })
  const c = await page.evaluate(async () => window.require('electron').ipcRenderer.invoke('vp', { cmd: 'handle.at', axis: 1 }))
  await send(1, c.x, c.y)
  await send(2, c.x, c.y - 0.05)
  await send(2, c.x, c.y - 0.1)
  await send(3, c.x, c.y - 0.1)
  await expect.poll(async () => (await pos()).y).toBeGreaterThan(start.y + 0.1)
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/pos' }).then((v) => v[1])).toBeGreaterThan(0.1)
  await page.keyboard.press(process.platform === 'darwin' ? 'Meta+z' : 'Control+z')
  await expect.poll(async () => (await pos()).y).toBeCloseTo(start.y)
})

test('pressing on a thing and dragging slides it along its level, as an edit that undoes', async () => {
  const pos = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'ship')
  const start = await pos()
  const send = (kind, x, y) => vp({ cmd: 'input.send', kind, x, y })
  // The middle of the handles, where they meet, is a free move. (Read after two fresh frames: the undo before redraws it.)
  const f = (await vp({ cmd: 'stats.get' })).frame
  await expect.poll(async () => (await vp({ cmd: 'stats.get' })).frame).toBeGreaterThan(f + 2)
  const at = (await vp({ cmd: 'handle.at', axis: 0 })).mid, mid = { x: at[0], y: at[1] }
  await send(1, mid.x, mid.y)
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).held).toBe('ship') // the pick under the press came back
  await send(2, mid.x + 0.05, mid.y)
  await send(2, mid.x + 0.12, mid.y + 0.04)
  await send(3, mid.x + 0.12, mid.y + 0.04)
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).held).toBe('')
  await expect.poll(async () => Math.hypot((await pos()).x - start.x, (await pos()).z - start.z)).toBeGreaterThan(0.1)
  expect((await pos()).y).toBeCloseTo(start.y)
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/pos' }).then((v) => Math.hypot(v[0] - start.x, v[2] - start.z))).toBeGreaterThan(0.1)
  await page.keyboard.press(process.platform === 'darwin' ? 'Meta+z' : 'Control+z')
  await expect.poll(async () => (await pos()).x).toBeCloseTo(start.x)
})

test('a quick flick, let go before the pick under it comes back, still moves the thing', async () => {
  const pos = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'ship')
  const start = await pos()
  const f = (await vp({ cmd: 'stats.get' })).frame
  await expect.poll(async () => (await vp({ cmd: 'stats.get' })).frame).toBeGreaterThan(f + 2)
  const [x, y] = (await vp({ cmd: 'handle.at', axis: 0 })).mid
  // All at once: press, move and let go reach the viewport in one frame.
  await Promise.all([[1, x, y], [2, x - 0.06, y], [3, x - 0.08, y + 0.02]].map(([kind, a, b]) => vp({ cmd: 'input.send', kind, x: a, y: b })))
  await expect.poll(async () => Math.hypot((await pos()).x - start.x, (await pos()).z - start.z)).toBeGreaterThan(0.1)
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/pos' }).then((v) => Math.hypot(v[0] - start.x, v[2] - start.z))).toBeGreaterThan(0.1)
  await page.keyboard.press(process.platform === 'darwin' ? 'Meta+z' : 'Control+z')
  await expect.poll(async () => (await pos()).x).toBeCloseTo(start.x)
})

test('a press on nothing and a drag turns the camera, and moves nothing', async () => {
  const before = (await vp({ cmd: 'scene.get' })).objects.map((o) => [o.x, o.y, o.z])
  const send = (kind, x, y) => vp({ cmd: 'input.send', kind, x, y })
  await send(1, 0.03, 0.05)
  await page.waitForTimeout(100)
  await send(2, 0.1, 0.05)
  await send(3, 0.1, 0.05)
  expect((await vp({ cmd: 'scene.get' })).objects.map((o) => [o.x, o.y, o.z])).toEqual(before)
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
})

test('the floor under a point is where a drag from a panel lands, and a pick on the floor is a miss', async () => {
  const r = await vp({ cmd: 'floor.at', x: 0.5, y: 0.9 })
  expect(r.hit).toBe(true)
  expect((await vp({ cmd: 'pick', x: 0.5, y: 0.97 })).hit).toBe(false) // the floor is drawn there, but it isn't a thing
  expect(r.pos[1]).toBeLessThanOrEqual(0) // y = 0, or under the lowest thing
  // Lower in the picture is nearer the camera, and a point near the horizon stops a few camera lengths out.
  const far = await vp({ cmd: 'floor.at', x: 0.5, y: 0.3 })
  expect(far.hit).toBe(true)
  expect(Math.hypot(far.pos[0], far.pos[2])).toBeGreaterThan(Math.hypot(r.pos[0], r.pos[2]))
  expect(Math.hypot(far.pos[0], far.pos[2])).toBeLessThan(100)
})

test("the light switches between the editor's work light and the game's own, and the scene draws in both", async () => {
  const shot = async (name) => {
    const file = path.join(os.tmpdir(), `keel-light-${name}-${process.pid}.png`)
    await vp({ cmd: 'capture.frame', path: file })
    await expect.poll(() => fs.existsSync(file) && fs.statSync(file).size > 1000).toBe(true)
    const data = fs.readFileSync(file).toString('base64')
    fs.rmSync(file)
    return data
  }
  expect((await vp({ cmd: 'scene.get' })).light).toBe('editor')
  const work = await shot('editor')
  await page.getByTestId('light').click()
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).light).toBe('game')
  await expect(page.getByTestId('light')).toContainText('Game')
  expect(await shot('game')).not.toBe(work)
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
  await page.getByTestId('light').click()
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).light).toBe('editor')
})

test('a killed viewport comes back with the scene', async () => {
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('vp-pid'))
  process.kill(pid, 'SIGKILL')
  await expect(page.locator('.bar, .status').first()).toContainText('back in', { timeout: 5000 })
  await ready()
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
})

test('a real mouse click reaches the viewport on the readback path', async () => {
  test.skip(process.platform !== 'linux', 'the other systems take the mouse in a native view')
  const r = await page.locator('.live-canvas').boundingBox()
  await page.mouse.click(r.x + r.width / 2, r.y + r.height / 2)
  await expect(page.getByTestId('Viewport')).toContainText('Picked in')
})

test('Lit, Wire and Parts draw different pictures, and picks still work in each', async () => {
  const shots = []
  for (const mode of ['lit', 'wire', 'parts']) {
    await vp({ cmd: 'view.mode', mode })
    const file = path.join(os.tmpdir(), `keel-view-${mode}-${process.pid}.png`)
    await vp({ cmd: 'capture.frame', path: file })
    await expect.poll(() => fs.existsSync(file) && fs.statSync(file).size > 1000).toBe(true)
    shots.push(fs.readFileSync(file).toString('base64'))
    fs.rmSync(file)
    await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
  }
  expect(new Set(shots).size).toBe(3)
  await vp({ cmd: 'input.click', x: 0.5, y: 0.5 })
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).selectedPart ?? -1).toBeGreaterThanOrEqual(0)
  await vp({ cmd: 'view.mode', mode: 'lit' })
})

test('resizing and docking keep the picture whole and moving', async () => {
  await page.keyboard.press('1')
  const size = (w, h) => app.evaluate(({ BrowserWindow }, [a, b]) => { const m = BrowserWindow.getAllWindows().find((x) => x.getTitle().includes('KEEL')); m.setContentSize(a, b) }, [w, h])
  const before = await vp({ cmd: 'stats.get' })
  for (let i = 0; i < 30; i++) { await size(1100 + i * 10, 760 + i * 5); await page.waitForTimeout(16) }
  const during = await vp({ cmd: 'stats.get' })
  console.log(`resize: ${during.frame - before.frame} frames, frame p99 ${during.p99} ms, ${during.width} x ${during.height}, work p50 ${during.work50} p99 ${during.work99}`)
  expect(during.frame - before.frame).toBeGreaterThan(5) // software drawing on Linux runs near 15 frames a second
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
})
