// Runs `molten fmt -` on a buffer. No vscode here, so it runs under plain node too.
'use strict'
const { spawn } = require('node:child_process')
const { existsSync } = require('node:fs')
const { homedir } = require('node:os')
const { join } = require('node:path')

// The setting if it's set, then ~/.keel/bin/molten, then molten on PATH.
function moltenPath(setting) {
  if (setting && setting.trim()) return setting.trim().replace(/^~(?=\/|$)/, homedir())
  const keel = join(homedir(), '.keel', 'bin', 'molten')
  return existsSync(keel) ? keel : 'molten'
}

// Resolves { ok: true, text } or { ok: false, error, diagnostics }. Never rejects.
function formatText(binary, text, path, timeoutMs = 3000) {
  return new Promise((resolve) => {
    let out = ''
    let err = ''
    let done = false
    const finish = (result) => {
      if (done) return
      done = true
      clearTimeout(timer)
      resolve(result)
    }
    let child
    try {
      child = spawn(binary, ['fmt', '-', '--json', '--path', path || '<buffer>'], { stdio: ['pipe', 'pipe', 'pipe'] })
    } catch (e) {
      return finish({ ok: false, error: `can't run ${binary}: ${e.message}`, diagnostics: [] })
    }
    const timer = setTimeout(() => {
      child.kill()
      finish({ ok: false, error: `molten fmt took longer than ${timeoutMs} ms`, diagnostics: [] })
    }, timeoutMs)
    child.stdout.setEncoding('utf8')
    child.stderr.setEncoding('utf8')
    child.stdout.on('data', (d) => (out += d))
    child.stderr.on('data', (d) => (err += d))
    child.on('error', (e) => finish({ ok: false, error: `can't run ${binary}: ${e.message}. Set molten.path.`, diagnostics: [] }))
    child.on('close', (code) => {
      if (code === 0) return finish({ ok: true, text: out })
      let diagnostics = []
      try {
        diagnostics = JSON.parse(err).diagnostics || []
      } catch {}
      const first = diagnostics[0]
      finish({ ok: false, error: first ? `${first.code}: ${first.message}` : (err.trim() || `molten fmt exited with ${code}`), diagnostics })
    })
    child.stdin.on('error', () => {})
    child.stdin.end(text)
  })
}

module.exports = { moltenPath, formatText }
