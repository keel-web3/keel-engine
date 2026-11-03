// The Work view, for developer mode: KEEL's sprint branches, what each is for and touches, and the gate results and
// stills their sessions left in the notes folder. Read-only. [private]
const { execFile } = require('node:child_process')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')

const git = (repo, args) => new Promise((resolve) => {
  execFile('git', ['-C', repo, ...args], { maxBuffer: 1 << 24 }, (e, out) => resolve(e ? '' : String(out)))
})
const pictures = /\.(png|jpe?g|gif|webp)$/i

/** Every note and every folder of pictures under the notes root, one folder deep in each session's folder. */
function readNotes(root) {
  const notes = [], stills = []
  const dirs = (d) => { try { return fs.readdirSync(d, { withFileTypes: true }) } catch { return [] } }
  for (const s of dirs(root).filter((e) => e.isDirectory())) {
    const at = path.join(root, s.name)
    // A notes root may itself be one session's folder.
    for (const e of [{ name: '', isDirectory: () => true }, ...dirs(at)]) {
      const p = e.name ? path.join(at, e.name) : at
      if (e.name.endsWith('.md')) notes.push({ file: p, name: e.name.slice(0, -3) })
      else if (e.isDirectory()) {
        const shots = dirs(p).filter((f) => pictures.test(f.name)).map((f) => path.join(p, f.name))
        if (shots.length) stills.push({ folder: p, name: path.basename(p), shots })
      }
    }
  }
  return { notes, stills }
}

/** The lines of a note's tables that say how a check went. */
const gateRows = (text) => text.split('\n').filter((l) => /^\|/.test(l) && !/^\|\s*-/.test(l) && /passed|failed|identical|different|compared|overrun|clean|ms\b|fps/i.test(l))
  .map((l) => l.split('|').slice(1, -1).map((c) => c.trim()))
/** A note's title and its first paragraph. */
function about(text) {
  const lines = text.split('\n')
  const title = (lines.find((l) => l.startsWith('# ')) ?? '').slice(2).trim()
  const para = []
  for (const l of lines.slice(lines.findIndex((l) => l.startsWith('# ')) + 1)) {
    if (!l.trim()) { if (para.length) break; else continue }
    if (/^[#|`]/.test(l)) { if (para.length) break; else continue }
    para.push(l.trim())
  }
  return { title, text: para.join(' ') }
}

function makeWork({ repo, notesRoot }) {
  /** The sprint branches, newest first, with whether engine-line has each yet. */
  async function branches() {
    const out = await git(repo, ['for-each-ref', '--sort=-committerdate', 'refs/heads/sprint', '--format=%(refname:short)%09%(committerdate:unix)%09%(subject)'])
    if (!out) return { branches: [], error: 'No sprint branches here' }
    const merged = new Set((await git(repo, ['branch', '--format=%(refname:short)', '--merged', 'sprint/engine-line'])).split('\n').filter(Boolean))
    const { notes, stills } = readNotes(notesRoot())
    const list = out.trim().split('\n').map((line) => {
      const [name, at, subject] = line.split('\t')
      const short = name.slice('sprint/'.length)
      // Its note: one named for it, else one that names the branch.
      const named = notes.find((n) => n.name === short) ?? notes.find((n) => { try { return fs.readFileSync(n.file, 'utf8').includes(`\`${name}\``) } catch { return false } })
      const text = named ? fs.readFileSync(named.file, 'utf8') : ''
      const shots = stills.filter((s) => s.name.startsWith(short) || (text && text.includes(s.name)))
      return {
        name, at: Number(at) * 1000, subject, line: name === 'sprint/engine-line', merged: name !== 'sprint/engine-line' && merged.has(name),
        note: named ? { file: named.file, ...about(text) } : null, gates: gateRows(text), stills: shots.map((s) => ({ folder: s.folder, name: s.name, count: s.shots.length })),
      }
    })
    return { branches: list, notesRoot: notesRoot() }
  }

  /** One branch: its commits past engine-line, and the targets and classes its changes reach. */
  async function branch(name) {
    if (!/^sprint\/[\w.-]+$/.test(name)) return { error: 'Not a sprint branch' }
    const base = name === 'sprint/engine-line' ? 'main' : 'sprint/engine-line'
    const log = (await git(repo, ['log', '--format=%h%x09%ct%x09%s', '-n', '40', `${base}..${name}`])).trim().split('\n').filter(Boolean)
      .map((l) => { const [hash, at, subject] = l.split('\t'); return { hash, at: Number(at) * 1000, subject } })
    const files = (await git(repo, ['diff', '--name-only', `${base}...${name}`])).trim().split('\n').filter(Boolean)
    const targets = [], classes = new Set()
    for (const f of files) {
      const m = /^recipes\/targets\/([\w-]+)\.json$/.exec(f)
      if (!m) continue
      targets.push(m[1])
      try { const cls = JSON.parse(await git(repo, ['show', `${name}:${f}`])).class; if (cls) classes.add(cls) } catch {}
    }
    const areas = [...new Set(files.map((f) => f.split('/').slice(0, 2).join('/')))].slice(0, 30)
    return { name, base, log, files: files.length, areas, targets, classes: [...classes] }
  }

  /** A folder of stills, paired as before and after where the names say so. */
  function stills(folder) {
    const root = path.resolve(notesRoot())
    if (!path.resolve(folder).startsWith(root + path.sep)) return { error: 'Not in the notes folder' }
    let shots
    try { shots = fs.readdirSync(folder).filter((f) => pictures.test(f)).sort() } catch { return { error: 'Not there' } }
    const pairs = [], alone = []
    const stem = (f) => f.replace(pictures, '').replace(/[-_.]?(before|after|base|new)$/i, '')
    const used = new Set()
    for (const f of shots) {
      if (used.has(f) || !/(before|base)$/i.test(f.replace(pictures, ''))) continue
      const after = shots.find((g) => g !== f && stem(g) === stem(f) && /(after|new)$/i.test(g.replace(pictures, '')))
      if (after) { pairs.push({ name: stem(f), before: path.join(folder, f), after: path.join(folder, after) }); used.add(f); used.add(after) }
    }
    for (const f of shots) if (!used.has(f)) alone.push(path.join(folder, f))
    return { folder, pairs, shots: alone }
  }

  return { branches, branch, stills }
}

const defaultNotes = () => process.env.KEEL_NOTES_DIR || path.join(os.homedir(), 'Library', 'Application Support', 'Claude', 'side-session-notes')

module.exports = { makeWork, defaultNotes, readNotes, gateRows }
