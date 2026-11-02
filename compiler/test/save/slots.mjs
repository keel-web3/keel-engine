// keel-save@1 in molten.js against packages/keel/src/save.ts, and the two slots on a store in memory.
// `node --experimental-strip-types slots.mjs DIR SAVE_TS`: DIR is a `--target browser` build of save/kinds.mol. Prints one line per check.
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

const [dir, saveTs] = process.argv.slice(2)
const M = await import(pathToFileURL(join(dir, 'molten.js')).href)
const { game } = await import(pathToFileURL(join(dir, 'game.js')).href)
const ts = await import(pathToFileURL(saveTs).href)
const say = (name, ok) => console.log(`${ok ? 'pass' : 'FAIL'} ${name}`)
const same = (a, b) => a !== null && b !== null && a.length === b.length && a.every((x, n) => x === b[n])

const enc = new TextEncoder()
const fields = [{ name: 'a', type: 0, value: -5n }, { name: 'b', type: 1, value: 1n }, { name: 'c', type: 2, value: Uint8Array.of(0, 255, 7) }, { name: 'molten.0', type: 3, value: enc.encode('{"x":"é"}') }]
const mine = M.encode_save({ name: 'game', version: 3, sequence: 9, fields })
const theirs = ts.encodeSave({ name: 'game', version: 3, sequence: 9, fields: new Map([['a', -5n], ['b', true], ['c', Uint8Array.of(0, 255, 7)], ['molten.0', '{"x":"é"}']]) })
say('encode matches save.ts byte for byte', same(mine, theirs))
const back = M.decode_save(theirs)
say('decode reads save.ts bytes', back !== null && back.sequence === 9 && back.fields[0].value === -5n && M.text_of_save(back) === '{"x":"é"}')
const torn = theirs.slice(0, theirs.length - 3)
say('a torn file is refused', M.decode_save(torn) === null)

const items = new Map()
const store = { read: async (n) => items.get(n) ?? null, write: async (n, b) => { items.set(n, b.slice()); return true }, remove: async (n) => items.delete(n) }
const g = M.new_game(game, 1)
const keeper = new M.Keeper(store)
say('nothing to restore at first', (await keeper.restore(g)) === false)
for (let n = 0; n < 3; n += 1) M.one_frame(g, [])
say('first keep lands in slot 0', (await keeper.keep(g)) === true && M.decode_save(items.get('kinds-test.0')).sequence === 1 && !items.has('kinds-test.1'))
M.one_frame(g, [])
await keeper.keep(g)
say('second keep lands in slot 1', M.decode_save(items.get('kinds-test.1')).sequence === 2)
const text = M.save_text(g)
const fresh = M.new_game(game, 1)
say('restore brings the newest back', (await new M.Keeper(store).restore(fresh)) && M.save_text(fresh) === text)
M.one_frame(g, [])
await keeper.keep(g)
say('third keep goes to slot 0 again', M.decode_save(items.get('kinds-test.0')).sequence === 3)
items.set('kinds-test.0', items.get('kinds-test.0').slice(0, 40))
const fell = await new M.SaveSlots(store, 'kinds-test').load()
say('a torn newest slot falls back to the last good one', fell.save?.sequence === 2 && fell.fell_back === true)
const other = M.new_game(game, 1)
say('the fallback loads', (await new M.Keeper(store).restore(other)) && M.save_text(other) === text)
const file = await keeper.export_file(g)
say('export gives the newest good slot', M.decode_save(file)?.sequence === 2)
const items2 = new Map()
const store2 = { read: async (n) => items2.get(n) ?? null, write: async (n, b) => { items2.set(n, b.slice()); return true }, remove: async (n) => items2.delete(n) }
const g2 = M.new_game(game, 1)
const k2 = new M.Keeper(store2)
say('import takes a good file', (await k2.import_file(g2, file)) && (await k2.restore(g2)) && M.save_text(g2) === text)
const wrong = M.encode_save({ name: 'kinds-test', version: 1, sequence: 1, fields: [{ name: 'molten.0', type: 3, value: enc.encode('{"schema":"molten-save@1"}') }] })
say('import refuses a file that is not this game', (await k2.import_file(g2, wrong)) === false)
const big = M.save_of_text('x', 'y'.repeat(130000))
say('long text goes in 60000-byte pieces', big.fields.length === 3 && big.fields[2].name === 'molten.2' && M.text_of_save(M.decode_save(M.encode_save(big))) === 'y'.repeat(130000))
