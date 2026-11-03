// Target setup: what each machine forces, what the game's `target` sections set on top, and what a build ends up with.
// An edit is tried on a copy of the game first, formatted and checked, with its source diff and its art after. Only
// Apply writes the game's own file, and only if that file hasn't changed since. [private]
const { execFile } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')

/** Where a section's `{` block ends: the line of its closing brace, from the line its `target` word is on. */
function closingLine(lines, from) {
  let depth = 0, opened = false
  for (let i = from - 1; i < lines.length; i += 1) {
    const text = lines[i].replace(/"(?:[^"\\]|\\.)*"/g, '""').replace(/\/\/.*$/, '')
    for (const c of text) {
      if (c === '{') { depth += 1; opened = true }
      else if (c === '}' && --depth === 0 && opened) return i + 1
    }
  }
  return -1
}

/** Lines the same, taken out and put in, by the longest run they share. */
function lineDiff(a, b) {
  const n = a.length, m = b.length
  const keep = Array.from({ length: n + 1 }, () => new Uint16Array(m + 1))
  for (let i = n - 1; i >= 0; i -= 1) for (let j = m - 1; j >= 0; j -= 1) keep[i][j] = a[i] === b[j] ? keep[i + 1][j + 1] + 1 : Math.max(keep[i + 1][j], keep[i][j + 1])
  const out = []
  let i = 0, j = 0
  while (i < n || j < m) {
    if (i < n && j < m && a[i] === b[j]) { out.push({ kind: 'same', text: a[i], at: j + 1 }); i += 1; j += 1 }
    else if (j < m && (i === n || keep[i][j + 1] >= keep[i + 1][j])) { out.push({ kind: 'add', text: b[j], at: j + 1 }); j += 1 }
    else { out.push({ kind: 'del', text: a[i], at: j + 1 }); i += 1 }
  }
  // Only what changed, with two lines either side.
  const near = out.map((r, k) => out.slice(Math.max(0, k - 2), k + 3).some((x) => x.kind !== 'same'))
  return out.flatMap((r, k) => (near[k] ? [r] : k > 0 && near[k - 1] ? [{ kind: 'gap' }] : []))
}

const fixText = (indent, fixPath, fields) => `${indent}fix ${fixPath}${fields.map((f) => ` ${f.name}: ${f.value}`).join('')}`

function makeSetup({ play, userData }) {
  let found = null // the game's sections as written, read again when its files change
  let foundKey = ''
  const pending = new Map() // a preview by its token: the file, its text before and after, and the copy it was tried in
  let next = 0

  const run = (args) => new Promise((resolve) => execFile(play.moltenExe, args, { env: play.moltenEnv(), maxBuffer: 1 << 25 }, (e, stdout, stderr) => resolve({ code: e ? (e.code ?? 1) : 0, out: String(stdout), err: String(stderr) })))
  const json = async (args) => {
    const r = await run([...args, '--json'])
    try { return JSON.parse(r.out) } catch { return { ok: false, diagnostics: [{ message: (r.out || r.err).trim().slice(0, 400) || 'molten gave no answer' }] } }
  }
  const first = (r) => r?.diagnostics?.[0]?.message || r?.error || 'Molten refused it'

  async function sections(entry) {
    const key = `${play.keyOf(entry)}|${play.keyOf(path.join(play.examples, 'ship.mol'))}`
    if (found && key === foundKey) return found
    // `molten targets ENTRY` lists each section as written. A game that doesn't read has none: `check` says why.
    const r = await json(['targets', entry])
    if (!r.sectionsWritten) return { error: r.targets ? first(await json(['check', entry])) : first(r) }
    found = { sections: r.sectionsWritten }
    foundKey = key
    return found
  }

  // Which layer a section is for this target: all, a group or filter, its class's, its machine's own, or none. As the
  // compiler reads it: Molten says which targets each section reaches.
  const layerOf = (s, t) => (s.reaches ? (s.reaches.includes(t.id) ? s.layer : null) : s.classes.includes(t.cls) ? 'class' : s.machine === t.id ? 'machine' : null)
  const rank = { all: 0, group: 1, class: 2, machine: 3 }
  /** A scope's section header: `all`, a group's name, `where FILTER`, or the class's or machine's. */
  const wideScope = (scope) => scope !== 'machine' && scope !== 'class'
  const filterOf = (scope) => (scope.startsWith('where ') ? scope.slice(6).trim().replace(/\s+/g, ' ') : '')

  /** The targets a scope reaches, before it's written. */
  async function covers(scope, id) {
    const all = await play.targets()
    if (all.error) return all
    const t = all.targets.find((x) => x.id === id)
    if (scope === 'machine') return { targets: [id] }
    if (scope === 'class') return { targets: all.targets.filter((x) => x.cls === t?.cls).map((x) => x.id) }
    const r = await json(['targets', '--where', filterOf(scope) || scope])
    return r.targets ? { targets: r.targets, filter: r.filter ?? filterOf(scope) } : { error: r.diagnostics?.[0]?.message ?? 'That filter doesn\'t read' }
  }

  /** Everything that sets a target up, by where it comes from. */
  async function layers(id) {
    const all = await play.targets()
    if (all.error) return all
    const t = all.targets.find((x) => x.id === id)
    if (!t) return { error: `No target called ${id}` }
    const cls = all.classes.find((c) => c.id === t.cls) ?? null
    const file = path.join(all.profiles, `${id}.json`)
    let profile = null
    try { profile = JSON.parse(fs.readFileSync(file, 'utf8')) } catch {}
    const forced = { cls, profile: profile && { file, budgets: profile.budgets ?? {}, art: profile.art ?? null, generate: profile.generate ?? '', forms: profile.forms ?? [], route: profile.route ?? '', judgedOn: profile.judgedOn ?? [], maxBytes: profile.maxBytes ?? null, toolchain: profile.toolchain ?? null } }
    if (!all.file) return { target: t, forced, game: null }
    // Molten names files by their real path, so the entry is compared by its real path too.
    const entry = fs.realpathSync(all.file)
    const sec = await sections(entry)
    if (sec.error) return { target: t, forced, game: { entry, name: path.basename(entry), error: sec.error } }
    // The class's sections go first and the machine's on top, so where both set one thing, the machine's wins.
    const mark = sec.sections.map((s) => ({ ...s, layer: layerOf(s, t) }))
    const applied = mark.filter((s) => s.layer).sort((a, b) => rank[a.layer] - rank[b.layer])
    const finals = new Map()
    for (const s of applied) {
      for (const f of s.fixes) {
        const was = finals.get(f.path)
        finals.set(f.path, { ...f, from: s.name, layer: s.layer, file: s.file, shared: s.shared, over: was ? { from: was.from, fields: was.fields, line: was.line, file: was.file } : null })
      }
    }
    const fresh = mark.some((s) => s.file === entry && s.class)
    return { target: t, forced, game: { entry, name: path.basename(entry), applied, all: mark, final: [...finals.values()], fresh, others: mark.filter((s) => !s.layer).map((s) => s.name) } }
  }

  /** Tries a change on a copy of the game. `change` is one fix line for this machine or its class, or `rename`, which
   *  writes a file's old section names as their classes. */
  async function preview(id, change) {
    const l = await layers(id)
    if (l.error) return l
    const { target: t, forced, game } = l
    if (!game || game.error) return { error: game?.error ?? 'This project names no game yet. Set its `entry` in molten.json.' }
    let file = game.entry
    let text = fs.readFileSync(file, 'utf8')
    let after = text
    let line = 0
    let where = ''
    if (change.rename) {
      where = 'Writes this file\'s sections by their class names'
    } else {
      const { path: fixPath, fields, scope } = change
      const lines = text.split('\n')
      const has = (s) => s.fixes.find((f) => f.path === fixPath)
      const layer = scope === 'machine' ? 'machine' : 'class'
      const wide = wideScope(scope), filter = filterOf(scope)
      // A wide scope's own section, wherever it is, even one that doesn't reach this target.
      const mine = wide ? game.all.filter((s) => (filter ? s.name === 'where' && s.filter === filter : s.name === scope)) : game.applied.filter((s) => s.layer === layer)
      const section = mine.find(has) ?? mine.find((s) => s.file === game.entry)
      if (section) {
        file = section.file
        text = fs.readFileSync(file, 'utf8')
        const ls = text.split('\n')
        const at = has(section)
        if (at) {
          const indent = ls[at.line - 1].match(/^\s*/)[0]
          ls.splice(at.line - 1, at.endLine - at.line + 1, fixText(indent, fixPath, fields))
          line = at.line
          where = `Changes the line in \`target ${section.name}\``
        } else {
          const close = closingLine(ls, section.line)
          if (close < 0) return { error: `Can't find where \`target ${section.name}\` ends in ${path.basename(file)}` }
          const indent = `${ls[section.line - 1].match(/^\s*/)[0]}  `
          const before = ls[close - 1]
          const brace = before.lastIndexOf('}')
          if (before.slice(0, brace).trim()) {
            // `target ps1 { }` on one line: open it up.
            ls.splice(close - 1, 1, before.slice(0, brace).replace(/\s*$/, ''), fixText(indent, fixPath, fields), `${before.match(/^\s*/)[0]}}${before.slice(brace + 1)}`)
            line = close + 1
          } else {
            ls.splice(close - 1, 0, fixText(indent, fixPath, fields))
            line = close
          }
          where = `Adds a line to \`target ${section.name}\``
        }
        after = ls.join('\n')
      } else {
        // No section for it yet: one goes at the end of the game's file.
        const name = wide ? (filter ? `where ${filter}` : scope) : scope === 'machine' ? t.id : forced.cls?.section
        if (!name) return { error: `${t.label} has no class section to write to` }
        const old = game.applied.some((s) => s.file === game.entry && !s.class)
        if (scope === 'class' && !game.fresh && old) return { error: 'rename', message: `${game.name} writes its sections by old names, like \`target gbc\`. A \`target ${name}\` section beside them would make each old name stand for its machine alone. Write them by their class names first.` }
        if (scope === 'machine' && !game.fresh && wholeClass(t, forced)) return { error: 'rename', message: `In ${game.name}, \`target ${t.id}\` stands for every ${forced.cls.label} machine. Write its sections by their class names first, so \`target ${t.id}\` can mean ${t.label} alone.` }
        after = `${text.replace(/\s*$/, '')}\n\ntarget ${name} {\n${fixText('  ', fixPath, fields)}\n}\n`
        line = after.split('\n').length - 2
        where = `Adds a \`target ${name}\` section${wide ? '' : scope === 'machine' ? ` for ${t.label} alone` : ` for every ${forced.cls.label} machine`}`
      }
    }
    // The copy: the game's folder, with the change, formatted the one way Molten writes it.
    next += 1
    const dir = path.join(userData, 'setup-preview', String(next))
    fs.rmSync(path.join(userData, 'setup-preview'), { recursive: true, force: true })
    fs.mkdirSync(dir, { recursive: true })
    const home = path.dirname(game.entry)
    for (const f of fs.readdirSync(home).filter((x) => x.endsWith('.mol'))) fs.copyFileSync(path.join(home, f), path.join(dir, f))
    const copy = path.join(dir, path.basename(file))
    if (path.dirname(file) !== home && fs.existsSync(path.join(home, path.basename(file)))) return { error: `${path.basename(file)} is in two folders, so the change can't be tried on a copy` }
    fs.writeFileSync(copy, after)
    const fmt = await run(['fmt', copy, '--write', ...(change.rename ? ['--sections'] : [])])
    if (fmt.code !== 0) return { error: fmt.out.trim().split('\n')[0] || 'Molten couldn\'t read the change' }
    after = fs.readFileSync(copy, 'utf8')
    if (after === text) return { error: 'That changes nothing' }
    const entry = path.join(dir, path.basename(game.entry))
    const back = (r) => (r.diagnostics ?? []).map((d) => ({ ...d, file: d.file ? path.join(path.dirname(file), path.basename(d.file)) : d.file }))
    // The art after, which also checks the cut. A class with no pictures yet is checked on its own.
    const art = await json(['art', entry, '--target', id])
    let ok = !!art.schema || art.diagnostics?.[0]?.code === 'MOL0516'
    let checked = ok ? { ok: true } : { ok: false, diagnostics: back(art) }
    // A scope wider than one class reaches other targets too: `check` plays each, so a conflict shows up.
    const scope = change.scope ?? 'class'
    const reach = change.rename ? { targets: [id] } : await covers(scope, id)
    if (ok && !change.rename && wideScope(scope)) {
      const c = await json(['check', entry])
      if (c.ok === false || (c.diagnostics ?? []).some((d) => d.severity === 'error')) checked = { ok: false, diagnostics: back(c) }
    }
    const token = `p${next}`
    pending.set(token, { file, before: text, after, entry, dir, line })
    return { token, file, name: path.basename(file), shared: path.dirname(file) !== home, where, line, covers: reach.targets ?? [], diff: lineDiff(text.split('\n'), after.split('\n')), checked, art: art.schema ? { ...art, entry: path.basename(game.entry), example: false } : null }
  }
  // A machine whose id is its class's old cut name: in a file that names no class, its section is the whole class.
  const wholeClass = (t, forced) => forced.cls && t.id === { 'tiles-8': 'gbc', 'tiles-16': 'gbc', 'early-3d': 'n64', 'fixed-gpu': 'n64', 'early-shaders': 'n64' }[t.cls]

  /** Writes a preview to the game, if its file is as it was. */
  function apply(token) {
    const p = pending.get(token)
    if (!p) return { error: 'That preview is gone. Make the change again.' }
    if (fs.readFileSync(p.file, 'utf8') !== p.before) return { error: `${path.basename(p.file)} changed since the preview. Make the change again.` }
    fs.writeFileSync(p.file, p.after)
    pending.clear()
    fs.rmSync(path.join(userData, 'setup-preview'), { recursive: true, force: true })
    found = null
    play.forget()
    return { ok: true, file: p.file, line: p.line }
  }

  /** What's kept, lowered and dropped, and each budget used. This builds with the target's toolchain. */
  async function fit(id, token) {
    const entry = token ? pending.get(token)?.entry : play.entryFile()
    if (!entry) return { error: token ? 'That preview is gone. Make the change again.' : 'This project has no game yet' }
    const r = await json(['fit', entry, '--target', id])
    return r.limits ? r : { error: first(r) }
  }

  /** A file of the game, for the source view: only the game's own files and the modules its sections are in. */
  function source(file) {
    const real = (f) => { try { return fs.realpathSync(f) } catch { return '' } }
    const entry = play.entryFile()
    const known = new Set([entry && real(entry), ...(found?.sections ?? []).map((s) => s.file)])
    // A file in the game's own folder counts too: after a change, the sections are read again only when asked.
    if (!known.has(real(file)) && !(entry && path.dirname(real(file)) === path.dirname(real(entry)) && file.endsWith('.mol'))) return { error: 'Not a file of this game' }
    return { file, name: path.basename(file), text: fs.readFileSync(file, 'utf8') }
  }

  // Each profile's facts, read once: they change only with the engine.
  let factList = null
  /** The Pipelines matrix: every target with its facts, and each thing the game's sections set, require or cut, with
   *  the section that wins for each target, as the build layers them. */
  async function pipelines() {
    const all = await play.targets()
    if (all.error) return all
    if (!factList) {
      const r = await json(['targets', '--facts'])
      factList = Object.fromEntries((r.targets ?? []).map((t) => [t.id, t.facts ?? {}]))
    }
    const entry = all.file ? fs.realpathSync(all.file) : null
    const sec = entry ? await sections(entry) : { sections: [] }
    if (sec.error) return { error: sec.error }
    const rows = new Map()
    const row = (key, kind, label) => { if (!rows.has(key)) rows.set(key, { key, kind, label, cells: {} }) }
    for (const s of sec.sections) {
      for (const f of s.fixes) row(`fix ${f.path}`, f.kind === 'generate' ? 'generate' : 'fix', f.path)
      for (const p of s.pieces) row(`${p.kind} ${p.name}`, p.kind === 'require' ? 'require' : 'piece', `${p.kind} ${p.name}`)
    }
    for (const t of all.targets) {
      const mine = sec.sections.filter((s) => layerOf(s, t)).map((s) => ({ ...s, layer: layerOf(s, t) })).sort((a, b) => rank[a.layer] - rank[b.layer])
      for (const s of mine) {
        const at = (key, line, fields) => {
          const was = rows.get(key).cells[t.id]
          rows.get(key).cells[t.id] = { section: s.name, filter: s.filter ?? '', layer: s.layer, file: s.file, line, fields, over: was?.section ?? null }
        }
        for (const f of s.fixes) at(`fix ${f.path}`, f.line, f.fields.map((x) => `${x.name} ${x.value}`).join(' '))
        for (const p of s.pieces) at(`${p.kind} ${p.name}`, p.line, '')
      }
    }
    const classes = all.classes.map((c) => ({ id: c.id, label: c.label, section: c.section ?? null, art: c.art, generate: c.generate }))
    return {
      entry, classes,
      targets: all.targets.map((t) => ({ id: t.id, label: t.label, cls: t.cls, section: t.section ?? null, facts: factList[t.id] ?? {}, builds: t.cls !== 'modern-gpu' && t.cls !== 'browser' })),
      rows: [...rows.values()],
    }
  }

  return { layers, preview, apply, fit, source, covers, pipelines }
}

/** The games the Game menu offers: KEEL's own space game, its examples, and what was opened lately. */
/** The games to point a project at: the examples `molten examples` lists, each a project with its own entry, then
 *  KEEL's own test games that write target sections, then the ones opened lately. For developer mode. */
async function gameList({ play, projects, recent }) {
  const { examples } = await projects.examples()
  const known = examples.map((x) => {
    let entry = null
    try { entry = path.join(x.folder, JSON.parse(fs.readFileSync(path.join(x.folder, 'molten.json'), 'utf8')).entry) } catch {}
    return { entry: entry ?? x.folder, label: x.title, about: x.text, kind: 'example', file: entry, here: !!entry && fs.existsSync(entry) }
  })
  let tests = []
  try { tests = fs.readdirSync(play.examples).filter((f) => f.endsWith('.mol') && /^target /m.test(fs.readFileSync(path.join(play.examples, f), 'utf8'))).sort() } catch {}
  const engine = tests.map((f) => ({ entry: `@examples/${f}`, label: f.replace(/\.mol$/, ''), about: 'A test game in the compiler\'s examples', kind: 'test', file: path.join(play.examples, f), here: true }))
  const all = [...known, ...engine]
  const lately = (recent ?? []).filter((e) => !all.some((g) => g.entry === e)).map((e) => ({ entry: e, label: path.basename(e, '.mol'), about: e, kind: 'recent', file: e, here: fs.existsSync(e) }))
  return { games: [...all, ...lately], privateDir: play.privateDir(), current: null }
}

module.exports = { makeSetup, gameList, closingLine, lineDiff }
