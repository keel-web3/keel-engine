// One `molten lsp` for the editor's code view: diagnostics as Molten reports them, hover, the outline and where a name
// is defined. JSON-RPC over stdio, framed the LSP way. Started on first use, and again if it stops. [private]
const { spawn } = require('node:child_process')
const fs = require('node:fs')
const { pathToFileURL, fileURLToPath } = require('node:url')

function makeLsp({ exe, env, modulePaths, tell }) {
  let child = null, id = 0, buffer = Buffer.alloc(0), ready = null
  const waiting = new Map()
  const open = new Map() // uri -> version
  const diagnostics = new Map() // real path -> what Molten said last
  const asked = new Map() // real path -> the path the editor knows it by, since Molten may answer with either
  const realOf = (file) => { try { return fs.realpathSync(file) } catch { return file } }

  function send(msg) {
    const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...msg }))
    child.stdin.write(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]))
  }
  function read(chunk) {
    buffer = Buffer.concat([buffer, chunk])
    for (;;) {
      const end = buffer.indexOf('\r\n\r\n')
      if (end < 0) return
      const length = Number(/Content-Length: (\d+)/i.exec(buffer.slice(0, end).toString())?.[1] ?? 0)
      if (buffer.length < end + 4 + length) return
      const msg = JSON.parse(buffer.slice(end + 4, end + 4 + length).toString())
      buffer = buffer.slice(end + 4 + length)
      if (msg.id !== undefined && waiting.has(msg.id)) {
        const w = waiting.get(msg.id)
        waiting.delete(msg.id)
        if (msg.error) w.reject(new Error(msg.error.message))
        else w.resolve(msg.result)
      } else if (msg.method === 'textDocument/publishDiagnostics') {
        const real = realOf(fileURLToPath(msg.params.uri))
        diagnostics.set(real, msg.params.diagnostics)
        tell({ file: asked.get(real) ?? fileURLToPath(msg.params.uri), diagnostics: msg.params.diagnostics })
      }
    }
  }
  const request = (method, params) => new Promise((resolve, reject) => {
    const n = ++id
    waiting.set(n, { resolve, reject })
    send({ id: n, method, params })
  })

  function start() {
    if (ready) return ready
    if (!fs.existsSync(exe())) return Promise.reject(new Error("The Molten compiler isn't built"))
    child = spawn(exe(), ['lsp'], { env: env(), stdio: ['pipe', 'pipe', 'ignore'] })
    child.stdout.on('data', read)
    child.on('exit', () => {
      for (const w of waiting.values()) w.reject(new Error('molten lsp stopped'))
      waiting.clear()
      open.clear()
      child = null
      ready = null
      buffer = Buffer.alloc(0)
    })
    child.on('error', () => {})
    ready = request('initialize', { processId: process.pid, rootUri: null, capabilities: {}, initializationOptions: { modulePaths: modulePaths() } }).then((r) => { send({ method: 'initialized', params: {} }); return r })
    return ready
  }

  const uriOf = (file) => pathToFileURL(file).href
  /** Opens a file, or tells Molten its text again when it changed on disk. */
  async function see(file) {
    await start()
    const uri = uriOf(file), text = fs.readFileSync(file, 'utf8'), real = realOf(file)
    asked.set(real, file)
    if (!open.has(uri)) {
      diagnostics.delete(real)
      open.set(uri, { version: 1, text })
      send({ method: 'textDocument/didOpen', params: { textDocument: { uri, languageId: 'molten', version: 1, text } } })
    } else if (open.get(uri).text !== text) {
      const version = open.get(uri).version + 1
      open.set(uri, { version, text })
      diagnostics.delete(real) // what Molten said of the old text no longer holds
      send({ method: 'textDocument/didChange', params: { textDocument: { uri, version }, contentChanges: [{ text }] } })
    }
    return uri
  }
  const at = (uri, line, col) => ({ textDocument: { uri }, position: { line: line - 1, character: col - 1 } })

  return {
    /** The file's diagnostics, once Molten has read it. */
    async check(file) {
      await see(file)
      const real = realOf(file)
      for (let i = 0; i < 40 && !diagnostics.has(real); i++) await new Promise((r) => setTimeout(r, 50))
      return diagnostics.get(real) ?? []
    },
    async hover(file, line, col) { return request('textDocument/hover', at(await see(file), line, col)) },
    async symbols(file) { return request('textDocument/documentSymbol', { textDocument: { uri: await see(file) } }) },
    async definition(file, line, col) {
      const r = await request('textDocument/definition', at(await see(file), line, col))
      const loc = Array.isArray(r) ? r[0] : r
      return loc ? { file: fileURLToPath(loc.uri ?? loc.targetUri), line: (loc.range ?? loc.targetSelectionRange).start.line + 1 } : null
    },
    stop() { if (child) { request('shutdown', null).catch(() => {}).finally(() => { send({ method: 'exit' }); child?.kill() }) } },
  }
}

module.exports = { makeLsp }
