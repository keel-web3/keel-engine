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
  await page.locator('.dtab', { hasText: /^Shapes$/ }).dispatchEvent('pointerdown')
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
