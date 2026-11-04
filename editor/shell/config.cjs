// The game's own settings in its molten.json: whether it's deterministic, and how essential a piece with no word is,
// for the whole game and per target. Molten says what each target ends with and why; the editor changes one value in
// the file's text, keeps the person's formatting, and puts it back if Molten refuses it. [private]
const fs = require('node:fs')
const path = require('node:path')
const { parse, setTop, setTarget } = require('./jsonedit.cjs')

const words = ['core', 'faithful', 'close', 'loose', 'extra']

function makeConfig({ play }) {
  /** The molten.json whose entry is the open game, beside it or one folder up, as Molten finds it. */
  function fileOf() {
    const entry = play.entryFile()
    if (!entry) return null
    for (const dir of [path.dirname(entry), path.dirname(path.dirname(entry))]) {
      const file = path.join(dir, 'molten.json')
      try { if (path.resolve(dir, JSON.parse(fs.readFileSync(file, 'utf8')).entry ?? '') === entry) return file } catch {}
    }
    return null
  }
  /** What each targets entry itself says, not what it takes from a class or the project. */
  const ownOf = (raw, id) => {
    const e = (raw.targets ?? []).find((x) => typeof x === 'object' && x.target === id)
    return { deterministic: typeof e?.deterministic === 'boolean' ? e.deterministic : null, weight: typeof e?.weight === 'string' ? e.weight : null }
  }

  async function read() {
    const file = fileOf()
    if (!file) return { error: play.entryFile() ? 'This game has no molten.json of its own, so there\'s nowhere to keep these.' : 'This project has no game yet.' }
    let raw
    try { raw = JSON.parse(fs.readFileSync(file, 'utf8')) } catch (e) { return { error: `molten.json doesn't read: ${e.message}` } }
    const r = await play.molten(['project', path.dirname(file)])
    if (!r.project) return { error: r.diagnostics?.[0]?.message ?? 'Molten couldn\'t read the project' }
    const p = r.project
    return {
      file, words,
      deterministic: p.deterministic, deterministicWhy: p.deterministicWhy, saysDeterministic: typeof raw.deterministic === 'boolean',
      weight: p.weight?.word ?? 'core', weightWhy: p.weightWhy, saysWeight: typeof raw.weight === 'string',
      targets: (p.targets ?? []).map((t) => ({
        id: t.id, label: t.label, cls: t.class,
        deterministic: t.deterministic, deterministicFrom: t.deterministicFrom, deterministicWhy: t.deterministicWhy, clock: t.clock, entropy: t.entropy,
        weight: t.weight?.word ?? 'core', weightFrom: t.weightFrom, weightWhy: t.weightWhy,
        own: ownOf(raw, t.id),
      })),
    }
  }

  /** Sets one value: `target` absent is the whole game. `value` null clears it, so it's taken from further out. */
  async function set({ key, value, target }) {
    if (key !== 'deterministic' && key !== 'weight') return { error: `KEEL doesn't set ${key} here` }
    if (key === 'weight' && value !== null && !words.includes(value)) return { error: `${value} isn't a weight` }
    const file = fileOf()
    if (!file) return { error: 'This game has no molten.json of its own.' }
    const before = fs.readFileSync(file, 'utf8')
    let after
    try {
      if (target) {
        const r = setTarget(before, target, key, value ?? undefined)
        if (r.error) return { error: r.error }
        after = r.text
      } else after = setTop(before, key, value ?? undefined)
      parse(after)
    } catch (e) { return { error: `molten.json couldn't be changed safely: ${e.message}` } }
    if (after === before) return read()
    // Molten has the last word: a value it refuses (MOL0522), or one the game can't keep (it reads the clock in a game
    // now deterministic, MOL0405/0406, or where there's none, MOL0523), goes back. Errors the game had before aren't this change's.
    const errors = async () => {
      const p = await play.molten(['project', path.dirname(file)])
      const c = p.ok ? await play.molten(['check', play.entryFile()]) : p
      return (c.diagnostics ?? []).filter((d) => d.severity !== 'warning' && d.severity !== 'note')
    }
    const spot = (d) => `${d.code}:${d.file}:${d.span?.line}`
    const had = new Set((await errors()).map(spot))
    fs.writeFileSync(file, after)
    const fresh = (await errors()).filter((d) => !had.has(spot(d)))
    if (fresh.length) {
      fs.writeFileSync(file, before)
      // Said as what was tried: Molten's message quotes the value it was given, which molten.json no longer holds.
      const tried = `${target ? `${target}'s ` : ''}"${key}": ${value === null ? 'the game\'s' : JSON.stringify(value)}`
      return { ...(await read()), refused: `Setting ${tried} was refused, so molten.json is as it was. ${fresh[0].code}: ${fresh[0].message}` }
    }
    play.forget() // builds and the target list read the new value
    return read()
  }

  return { read, set }
}

module.exports = { makeConfig }
