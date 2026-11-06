// Run a capture-only process group and reap it on timeout or interruption.
import { spawn } from 'node:child_process'

export function runOwned(command, args, timeoutMs = 120000, graceMs = 1000, options = {}) {
  if (options.stdoutLimit !== undefined && (!Number.isSafeInteger(options.stdoutLimit) || options.stdoutLimit < 1 || options.stdoutLimit > 1048576)) throw Error('invalid owned stdout limit')
  return new Promise(resolve => {
    const child = spawn(command, args, { detached: process.platform !== 'win32', stdio: ['ignore', 'pipe', 'pipe'], cwd: options.cwd })
    let stderr = '', reason, killTimer, settled = false, stdoutSize = 0
    const stdoutChunks = []
    const stop = why => {
      if (reason) return
      reason = why
      signal('SIGTERM')
      killTimer = setTimeout(() => signal('SIGKILL'), graceMs)
    }
    const signal = name => {
      if (!child.pid) return
      try { if (process.platform === 'win32') child.kill(name); else process.kill(-child.pid, name) } catch (e) { if (e.code !== 'ESRCH') stderr += `\n${e.message}` }
    }
    const onTerm = () => stop('interrupted by SIGTERM')
    const onInt = () => stop('interrupted by SIGINT')
    process.once('SIGTERM', onTerm); process.once('SIGINT', onInt)
    const timer = setTimeout(() => stop('capture timed out'), timeoutMs)
    const capture = bytes => {
      stderr = (stderr + bytes.toString()).slice(-8192)
      if (options.fatalPattern && stderr.includes(options.fatalPattern)) stop('emulator reported fatal error')
    }
    child.stdout.on('data', bytes => {
      if (options.stdoutLimit === undefined) return capture(bytes)
      stdoutSize += bytes.length
      if (stdoutSize > options.stdoutLimit) return stop('structured stdout exceeds limit')
      stdoutChunks.push(bytes)
    })
    child.stderr.on('data', capture)
    const finish = (status, error) => {
      if (settled) return
      settled = true; clearTimeout(timer); clearTimeout(killTimer)
      process.removeListener('SIGTERM', onTerm); process.removeListener('SIGINT', onInt)
      resolve({ status, stderr, ...(options.stdoutLimit === undefined ? {} : { stdout: Buffer.concat(stdoutChunks).toString('utf8') }), error: reason || error })
    }
    child.once('error', e => finish(null, e.message))
    // A descendant may keep stderr open after its launcher exits.
    child.once('exit', () => signal('SIGKILL'))
    child.once('close', status => finish(status))
  })
}
