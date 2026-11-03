// Projects: a folder with a molten.json. The ones opened lately, KEEL's examples to start from, and new ones, which
// `molten new` makes. [private]
const { execFile } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')

/** What a project calls itself: molten.json's title, else its name, else its folder's. */
function nameOf(dir) {
  try {
    const m = JSON.parse(fs.readFileSync(path.join(dir, 'molten.json'), 'utf8'))
    return { name: m.name || path.basename(dir), title: m.title || m.name || path.basename(dir), molten: true }
  } catch {
    return { name: path.basename(dir), title: path.basename(dir), molten: false }
  }
}

function makeProjects({ play, settings, saveSettings }) {
  // The private repo's examples join KEEL's when its folder is set.
  const env = () => ({ ...play.moltenEnv(), ...(play.privateDir() ? { KEEL_PRIVATE_DIR: play.privateDir() } : {}) })
  const molten = (args) => new Promise((resolve) => {
    if (!fs.existsSync(play.moltenExe)) { resolve({ ok: false, diagnostics: [{ message: "The Molten compiler isn't built" }] }); return }
    execFile(play.moltenExe, [...args, '--json'], { env: env(), maxBuffer: 1 << 24 }, (_e, stdout) => {
      try { resolve(JSON.parse(stdout)) } catch { resolve({ ok: false, diagnostics: [{ message: `molten gave no answer: ${String(stdout).slice(0, 300)}` }] }) }
    })
  })
  const why = (r) => r.diagnostics?.[0]?.message || 'Molten said no'

  /** The projects opened lately that are still there, newest first. */
  const recent = () => (settings().recentProjects ?? []).filter((d) => fs.existsSync(d)).map((dir) => ({ dir, ...nameOf(dir) }))
  function remember(dir) {
    saveSettings({ lastProject: dir, recentProjects: [dir, ...(settings().recentProjects ?? []).filter((d) => d !== dir)].slice(0, 8) })
  }

  /** The examples Molten knows, from each examples.json. */
  async function examples() {
    const r = await molten(['examples'])
    return r.examples ? { examples: r.examples.filter((x) => x.present) } : { examples: [], error: why(r) }
  }

  /** A new project at `dir`: an empty game, or a copy of an example that's the user's own from then on. */
  async function make({ dir, example, title }) {
    if (fs.existsSync(dir) && fs.readdirSync(dir).length) return { error: `${path.basename(dir)} already has files in it. Pick a new folder.` }
    const r = await molten(['new', dir, ...(example ? ['--example', example] : []), ...(title ? ['--title', title] : [])])
    return r.ok ? { dir } : { error: why(r) }
  }

  // `molten project`, read again when molten.json changes.
  let seen = { key: '', view: null }
  async function info(dir) {
    if (!dir) return null
    let key
    try { key = `${dir}@${fs.statSync(path.join(dir, 'molten.json')).mtimeMs}` } catch { return null }
    if (seen.key !== key) {
      const r = await molten(['project', dir])
      seen = { key, view: r.project ? { ...r.project, problems: (r.diagnostics ?? []).map((d) => d.message) } : { error: why(r) } }
    }
    return seen.view
  }

  return { recent, remember, examples, make, info, nameOf }
}

module.exports = { makeProjects, nameOf }
