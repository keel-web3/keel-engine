// The design doc's system table, the action table, the palette and the dialog part. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { core, keel, launch, newProject, quit } from './launch.mjs'

const palette = process.platform === 'darwin' ? 'Meta+k' : 'Control+k'

/** Every clickable menu item, with where it sits. */
const menuItems = (app) => app.evaluate(({ Menu }) => {
  const out = []
  const walk = (menu, top) => { for (const i of menu.items) { if (i.submenu) walk(i.submenu, top ?? i.label); else if (i.id && /^[a-z]/.test(i.id) && !i.role) out.push({ id: i.id, label: i.label, accelerator: i.accelerator ?? '', top }) } }
  walk(Menu.getApplicationMenu())
  return out
})
const table = (page) => page.evaluate(() => window.__keel.actions.map((a) => ({ id: a.id, label: window.__keel.labelOf(a), keys: window.__keel.keysOf(a), shown: window.__keel.shortcut(a.id), tip: window.__keel.tip(a.id) })))

test.describe('this machine', () => {
  let app, page, p
  test.beforeAll(async () => {
    p = newProject()
    ;({ app, page } = await launch(p))
  })
  test.afterAll(() => quit(app))
  const pal = () => page.getByTestId('palette')

  test('menus, tooltips and palette agree with the action table', async () => {
    const rows = await table(page), menus = await menuItems(app)
    expect(new Set(rows.map((r) => r.id)).size).toBe(rows.length)
    for (const r of rows) {
      if (r.id === 'palette') continue
      const m = menus.find((x) => x.id === r.id)
      expect(m, r.id).toBeTruthy()
      expect(m.label).toBe(r.label)
      expect(m.accelerator).toBe(r.keys[0]?.includes('+') ? r.keys[0] : '')
    }
    await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('title', rows.find((r) => r.id === 'view.flow').tip)
    await expect(page.locator('.tab[data-view=flow] kbd')).toHaveText('2')
    await expect(page.getByTestId('overlay')).toHaveAttribute('title', rows.find((r) => r.id === 'scene.overlay').tip)
    await page.keyboard.press('3') // Recipe has no native picture, so this stays in the window
    await page.keyboard.press(palette)
    await expect(pal()).toBeVisible()
    for (const r of rows.filter((x) => x.id !== 'palette')) {
      const li = pal().locator(`[data-key="${r.id}"]`)
      await expect(li).toContainText(r.label)
      if (r.shown) await expect(li.locator('kbd')).toHaveText(r.shown)
    }
    await page.keyboard.press('Escape')
    await expect(pal()).toHaveCount(0)
  })

  test('palette finds commands, views, panels and objects by keyboard', async () => {
    const find = async (text) => {
      await page.keyboard.press(palette)
      await page.keyboard.type(text)
    }
    await find('flow')
    await expect(pal().locator('[aria-selected=true]')).toContainText('Flow')
    await page.keyboard.press('Enter')
    await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
    await find('why it')
    await expect(pal().locator('li').first()).toHaveAttribute('data-key', 'panel:Why it failed')
    await page.keyboard.press('Enter')
    await expect(page.locator('.tab[data-view=tests]')).toHaveAttribute('aria-selected', 'true')
    await find('pirat')
    await expect(pal().locator('li').first()).toHaveAttribute('data-key', 'object:pirates')
    await page.keyboard.press('ArrowDown')
    await page.keyboard.press('ArrowUp')
    await page.keyboard.press('Enter')
    await expect(page.getByTestId('inspector-name')).toHaveText('Pirates')
    await page.locator('[data-object=ship]').click()
    await page.keyboard.press('2')
    await find('zzzzqq')
    await expect(pal()).toContainText('Nothing matches')
    await page.keyboard.press('Escape')
    await page.keyboard.press('1')
  })

  test('over the native picture the palette is a small window', async () => {
    const before = app.windows().length
    const made = app.waitForEvent('window')
    await page.keyboard.press(palette)
    const win = await made
    await expect(win.getByTestId('palette')).toBeVisible()
    expect(await page.getByTestId('palette').count()).toBe(0)
    expect(await win.evaluate(() => innerHeight)).toBeLessThanOrEqual(368) // 360, plus rounding on a scaled Windows screen
    await win.locator('.palette-in').focus()
    await win.keyboard.type('flow')
    const closed = win.waitForEvent('close')
    win.keyboard.press('Enter').catch(() => {})
    await closed
    await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
    expect(app.windows().length).toBe(before)
    await page.keyboard.press('1')
  })

  test('a palette command can open a dialog over the native picture', async () => {
    let made = app.waitForEvent('window')
    await page.keyboard.press(palette)
    const win = await made
    await win.locator('.palette-in').focus()
    await win.keyboard.type('save work')
    made = app.waitForEvent('window')
    win.keyboard.press('Enter').catch(() => {}) // the window closes under the key
    const next = await made
    await expect(next.getByRole('dialog', { name: 'Save workspace' })).toBeVisible()
    await next.getByTestId('dialog-input').focus()
    const closed = next.waitForEvent('close')
    next.keyboard.press('Escape').catch(() => {})
    await closed
  })

  test('Show a file opens the project in the system file manager', async () => {
    await app.evaluate(({ shell }) => { shell.showItemInFolder = (f) => { globalThis.shown = f } })
    await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'file.reveal'))
    await expect.poll(() => app.evaluate(() => globalThis.shown)).toBe(path.join(p.project, 'scene.json'))
  })

  test('dialog buttons follow the system', async () => {
    const order = async (os, desktop) => {
      await page.evaluate(([o, d]) => { const r = document.documentElement.dataset; r.os = o; r.desktop = d }, [os, desktop])
      await page.keyboard.press('3')
      await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'window.save'))
      const got = await page.getByTestId('dialog-buttons').locator('button').evaluateAll((b) => b.map((x) => x.dataset.testid))
      await page.getByTestId('dialog-cancel').click()
      return got
    }
    const start = await page.evaluate(() => document.documentElement.dataset.os)
    const ok = ['dialog-ok', 'dialog-cancel'], cancel = ['dialog-cancel', 'dialog-ok']
    expect(await order('win', 'gnome')).toEqual(ok)
    expect(await order('lin', 'kde')).toEqual(ok)
    expect(await order('lin', 'gnome')).toEqual(cancel)
    expect(await order('mac', 'gnome')).toEqual(cancel)
    await page.evaluate((o) => { document.documentElement.dataset.os = o }, start)
    await page.keyboard.press('1')
  })

  test('a dialog over the native picture is a small window, and the same part', async () => {
    const made = app.waitForEvent('window')
    await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'settings'))
    const win = await made
    await expect(win.getByRole('dialog', { name: 'Settings' })).toBeVisible()
    await expect(win.getByTestId('custom-cursors')).toBeChecked()
    const closed = win.waitForEvent('close')
    await win.getByTestId('dialog-cancel').click()
    await closed
  })

  test('scrollbars follow the system', async () => {
    const bar = () => page.locator('.pb').first().evaluate((e) => getComputedStyle(e).scrollbarColor)
    const start = await page.evaluate(() => document.documentElement.dataset.os)
    await page.evaluate(() => { document.documentElement.dataset.os = 'win' })
    expect(await bar()).not.toBe('auto')
    await page.evaluate(() => { document.documentElement.dataset.os = 'mac' })
    expect(await bar()).toBe('auto')
    await page.evaluate(() => { document.documentElement.dataset.os = 'lin' })
    expect(await bar()).toBe('auto')
    await page.evaluate((o) => { document.documentElement.dataset.os = o }, start)
  })

  test('a panel in a floating window still edits', async () => {
    const made = app.waitForEvent('window')
    await page.locator('.dtab', { hasText: /^Inspector$/ }).dblclick()
    const win = await made
    const field = win.getByTestId('num-speed_cap')
    await field.fill('650')
    await field.press('Enter')
    await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(650)
    await keel(p.project, 'set', 'objects/ship/speed_cap', '655')
    await expect(field).toHaveValue('655')
    await win.locator('.doors button').nth(1).click()
    await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
    await page.keyboard.press('1')
    const key = process.platform === 'darwin' ? 'Meta+k' : 'Control+k'
    await win.keyboard.press(key) // shortcuts work from any window
    await expect.poll(() => app.windows().length).toBeGreaterThan(2)
    for (const w of app.windows()) { if (await w.getByTestId('palette').count()) w.keyboard.press('Escape').catch(() => {}) }
    await expect.poll(() => app.windows().length).toBe(2)
    await win.locator('.dtab', { hasText: /^Inspector$/ }).dblclick()
    await expect(page.locator('.dtab', { hasText: /^Inspector$/ })).toHaveCount(1)
  })

  test('the status bar is honest', async () => {
    await expect(page.locator('.status')).toContainText('sample')
    await expect(page.getByTestId('project')).toContainText('orbit-run')
    await expect(page.locator('.menu')).not.toContainText('checkpoint 41')
  })
})

test('the cursor switch is per user, drops custom cursors, and stays off', async () => {
  const p = newProject()
  let { app, page } = await launch(p)
  const cursor = () => page.locator('.dtab').first().evaluate((e) => getComputedStyle(e).cursor)
  await expect.poll(cursor).toContain('image-set')
  await page.keyboard.press('3')
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'settings'))
  await page.getByTestId('custom-cursors').uncheck()
  await page.getByTestId('dialog-ok').click()
  await expect.poll(cursor).toBe('grab')
  expect(JSON.parse(fs.readFileSync(path.join(p.data, 'settings.json'), 'utf8')).customCursors).toBe(false)
  expect(fs.readdirSync(path.join(p.project))).not.toContain('settings.json')
  await quit(app)
  ;({ app, page } = await launch(p))
  await expect.poll(cursor).toBe('grab')
  await quit(app)
})

for (const [os, settingsIn, redoKeys, reveal] of [['win', 'File', ['Ctrl+Y', 'Ctrl+Shift+Z'], 'Show in Explorer'], ['lin', 'Edit', ['Ctrl+Shift+Z', 'Ctrl+Y'], 'Open containing folder'], ['mac', 'KEEL', ['Cmd+Shift+Z'], 'Reveal in Finder']]) {
  test(`${os}: settings, redo keys, wording and shortcut text`, async () => {
    const { app, page } = await launch(newProject(), { KEEL_OS: os })
    const menus = await menuItems(app), rows = await table(page)
    expect(menus.find((m) => m.id === 'settings').top).toBe(settingsIn)
    expect(menus.find((m) => m.id === 'settings').accelerator).toBe(os === 'mac' ? 'Cmd+,' : 'Ctrl+,')
    expect(menus.find((m) => m.id === 'file.reveal').label).toBe(reveal)
    expect(rows.find((r) => r.id === 'edit.redo').keys).toEqual(redoKeys)
    expect(rows.find((r) => r.id === 'edit.redo').shown).toBe(os === 'mac' ? '⇧⌘Z' : redoKeys[0])
    expect(rows.find((r) => r.id === 'edit.undo').shown).toBe(os === 'mac' ? '⌘Z' : 'Ctrl+Z')
    if (os !== 'mac') {
      const field = page.getByTestId('num-speed_cap')
      await field.fill('610')
      await field.press('Enter')
      await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(610)
      await field.blur()
      for (const key of ['Control+z', 'Control+y', 'Control+z', 'Control+Shift+z']) {
        const was = await core(page, 'state.get', { path: 'objects/ship/speed_cap' })
        await page.keyboard.press(key)
        await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(was === 610 ? 600 : 610)
      }
    }
    await expect(page.locator('.menu .mi').first()).toBeVisible({ visible: os === 'win' })
    await quit(app)
  })
}

test('Mac: real window controls, and closing the last window keeps the app', async () => {
  test.skip(process.platform !== 'darwin', 'Mac only')
  const p = newProject()
  const { app, page } = await launch(p, { KEEL_KEEP_RUNNING: '1' })
  const shape = await app.evaluate(({ BrowserWindow }) => {
    const w = BrowserWindow.getAllWindows()[0]
    return { lights: w.getWindowButtonPosition?.(), full: w.isFullScreenable(), max: w.isMaximizable() }
  })
  expect(shape.lights).toEqual({ x: 10, y: 8 })
  expect(shape.full).toBe(true)
  const gone = page.waitForEvent('close')
  await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].close())
  await gone
  expect(await app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length)).toBe(0)
  const back = app.waitForEvent('window')
  await app.evaluate(({ app: a }) => a.emit('activate'))
  const page2 = await back
  await expect(page2.getByTestId('core-status')).toContainText('Core connected', { timeout: 10000 })
  await expect(page2.locator('[data-object=ship]')).toContainText('Player ship')
  await quit(app)
})

test('Windows and Linux: real window controls, and closing the last window quits', async () => {
  test.skip(process.platform === 'darwin', 'Windows and Linux only')
  const { app } = await launch(newProject())
  const shape = await app.evaluate(({ BrowserWindow }) => {
    const w = BrowserWindow.getAllWindows()[0]
    return { min: w.isMinimizable(), max: w.isMaximizable(), close: w.isClosable() }
  })
  expect(shape).toEqual({ min: true, max: true, close: true })
  const gone = app.waitForEvent('close')
  app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].close()).catch(() => {})
  await gone
})

test('open and save use the system dialogs, and a saved copy carries on with the edits', async () => {
  const p = newProject()
  const { app, page } = await launch(p)
  await page.getByTestId('num-speed_cap').fill('700')
  await page.getByTestId('num-speed_cap').press('Enter')
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(700)
  const copy = path.join(p.dir, 'second')
  const asked = await app.evaluate(({ dialog }, to) => {
    globalThis.asked = []
    dialog.showSaveDialog = async (_w, o) => { globalThis.asked.push(o.title); return { canceled: false, filePath: to } }
    dialog.showOpenDialog = async (_w, o) => { globalThis.asked.push(o.title); return { canceled: false, filePaths: [to] } }
  }, copy).then(() => page.evaluate(() => window.__keel.actions.find((a) => a.id === 'file.saveAs').run()))
  expect(asked).toBeUndefined()
  await expect.poll(() => fs.existsSync(path.join(copy, 'scene.json'))).toBe(true)
  await expect(page.getByTestId('core-status')).toContainText('Core connected', { timeout: 15000 })
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(700)
  expect(JSON.parse(fs.readFileSync(path.join(copy, 'scene.json'), 'utf8')).objects.ship.speed_cap).toBe(700)
  expect(fs.existsSync(path.join(copy, '.keel', 'local', 'ops.jsonl'))).toBe(true)
  expect((await core(page, 'history.list')).ops.length).toBe(0)
  await page.evaluate(() => window.__keel.actions.find((a) => a.id === 'file.open').run())
  await expect.poll(() => app.evaluate(() => globalThis.asked)).toEqual(['Save project as', 'Open project'])
  await quit(app)
})

test('a pinch zooms the Flow graph around the fingers, and a drag still follows the mouse', async () => {
  const p = newProject()
  const { app, page } = await launch(p)
  await page.keyboard.press('2')
  const node = page.locator('.node').first(), graph = page.getByTestId('flow-graph')
  await expect(node).toBeVisible()
  const pinch = (x, y, deltaY, ctrlKey = true) => graph.evaluate((e, a) => e.dispatchEvent(new WheelEvent('wheel', { ...a, bubbles: true, cancelable: true })), { clientX: x, clientY: y, deltaY, ctrlKey })
  const a = await node.boundingBox()
  await pinch(a.x + a.width / 2, a.y + a.height / 2, -40)
  const b = await node.boundingBox()
  expect(b.width / a.width).toBeCloseTo(Math.exp(0.4), 1)
  expect(Math.abs(b.x + b.width / 2 - (a.x + a.width / 2))).toBeLessThan(2)
  await pinch(b.x, b.y, -40, false)
  expect((await node.boundingBox()).width).toBe(b.width)
  await pinch(b.x, b.y, 2000)
  expect((await node.boundingBox()).width / a.width).toBeCloseTo(0.25, 1)
  await pinch(b.x, b.y, -91)
  const c = await node.boundingBox()
  await page.mouse.move(c.x + 10, c.y + 10)
  await page.mouse.down()
  await page.mouse.move(c.x + 70, c.y + 50, { steps: 3 })
  await page.mouse.up()
  const d = await node.boundingBox()
  expect(Math.abs(d.x - c.x - 60)).toBeLessThan(2)
  await quit(app)
})
