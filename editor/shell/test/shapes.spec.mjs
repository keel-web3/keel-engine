// Shapes as scene objects: placed by an agent's op.set or the Shapes panel, meshed by keel_shapes, edited in the Inspector. [private]
import { expect, test } from '@playwright/test'
import { core, launch, newProject, quit } from './launch.mjs'

let app, page
const vp = (msg) => page.evaluate((m) => window.require('electron').ipcRenderer.invoke('vp', m), msg)
const count = async () => (await vp({ cmd: 'stats.get' })).objects
const shipAt = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'ship')
/** Every pick over the middle of the frame that lands on `id`. */
const picks = async (id) => {
  const out = []
  for (let y = 0.3; y < 0.7; y += 0.05) for (let x = 0.3; x < 0.7; x += 0.05) {
    const r = await vp({ cmd: 'pick', x, y })
    if (r.hit && r.id === id) out.push(r.path)
  }
  return out
}

test.beforeAll(async () => {
  ;({ app, page } = await launch(newProject()))
  await expect.poll(count, { timeout: 30000 }).toBe(4)
})
test.afterAll(() => quit(app))

test('an agent places a shape with op.set, and a pick names it', async () => {
  const s = await shipAt()
  // where the ship was, in the middle of the frame, with the ship moved out of the way
  await core(page, 'op.set', { path: 'objects/ship/pos', value: [s.x + 1000, s.y, s.z] })
  await core(page, 'op.set', { path: 'objects/ball', value: { name: 'Ball', kind: 'shape', shape: { shape: 'sphere' }, pos: [s.x, s.y, s.z], yaw: 0, scale: 2 } })
  await expect.poll(count).toBe(5)
  await expect.poll(async () => (await picks('ball'))[0] ?? '').toMatch(/^sphere\(radius: 0\.5\)/)
})

test('a parameter edit meshes it again, and low-poly gives it sides', async () => {
  await core(page, 'op.set', { path: 'objects/ball/shape', value: { shape: 'sphere', params: { radius: 0.8 } } })
  await expect.poll(async () => (await picks('ball'))[0] ?? '').toMatch(/^sphere\(radius: 0\.8\)/)
  await core(page, 'op.set', { path: 'objects/ball/shape', value: { shape: 'sphere', params: { radius: 0.8 }, facets: { sides: 6 } } })
  await expect.poll(async () => (await picks('ball'))[0] ?? '').toMatch(/^sphere\(radius: 0\.8, sides: 6\)/)
})

test('a bad node is refused with the reason, and the rest still draws', async () => {
  await core(page, 'op.set', { path: 'objects/bad', value: { name: 'Bad', shape: { shape: 'teapot' }, pos: [0, 0, 0] } })
  await expect(page.locator('.status')).toContainText('teapot')
  await expect.poll(count).toBe(5)
  await core(page, 'op.delete', { path: 'objects/bad' })
})

test('the Shapes panel places one, and the Inspector edits it as an undoable edit', async () => {
  await page.locator('.dtab', { hasText: /^Shapes$/ }).click()
  await page.getByTestId('add-cylinder').click()
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cylinder-1']?.shape?.shape)).toBe('cylinder')
  await expect(page.getByTestId('shape-fields')).toBeVisible()
  const radius = page.getByTestId('shape-num-radius')
  await radius.fill('0.3')
  await radius.press('Enter')
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cylinder-1'].shape.params?.radius)).toBe(0.3)
  await page.getByTestId('shape-lowpoly').check()
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cylinder-1'].shape.facets?.sides)).toBe(6)
  await core(page, 'history.undo', { actor: 'you' })
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cylinder-1'].shape.facets)).toBeUndefined()
})

test('a shape dragged from the panel onto the picture lands on the floor there, and one undo takes it out', async () => {
  // (Still open from the test before.)
  await expect(page.getByTestId('add-cone')).toBeVisible()
  const from = await page.getByTestId('add-cone').boundingBox()
  const box = await page.getByTestId('Viewport').boundingBox()
  await page.mouse.move(from.x + from.width / 2, from.y + from.height / 2)
  await page.mouse.down()
  await page.mouse.move(box.x + box.width * 0.4, box.y + box.height * 0.6, { steps: 8 })
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cone-1']?.shape?.shape)).toBe('cone')
  const first = await page.evaluate(() => window.__keel.doc.value.objects['cone-1'].pos)
  await page.mouse.move(box.x + box.width * 0.6, box.y + box.height * 0.7, { steps: 8 })
  await page.mouse.up()
  // (It follows the pointer across the floor; which way that is in x and z depends on where the camera stands.)
  await expect.poll(() => page.evaluate(([x, z]) => { const p = window.__keel.doc.value.objects['cone-1'].pos; return Math.hypot(p[0] - x, p[2] - z) }, [first[0], first[2]])).toBeGreaterThan(0.05)
  const pos = await page.evaluate(() => window.__keel.doc.value.objects['cone-1'].pos)
  const floor = (await vp({ cmd: 'floor.at', x: 0.5, y: 0.9 })).pos[1]
  expect(pos[1]).toBeGreaterThan(floor) // standing on the floor, not sunk into it
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).selected).toBe('cone-1')
  await core(page, 'history.undo', { actor: 'you' })
  await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects['cone-1'])).toBeUndefined()
})
