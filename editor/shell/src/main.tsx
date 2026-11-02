import { flush } from 'weft'
import { render } from 'weft/dom'
import { setDial } from '@weft/warp'
import { Dock } from './App'
import { ipc, nodeRequire } from './store'
import './theme.css'
import './look.css'

setDial('density', 'compact')
// KEEL_OS lets tests and reviewers see another system's rules. Window chrome always stays this machine's.
const { env, platform } = nodeRequire('node:process')
document.documentElement.dataset.os = env.KEEL_OS || ({ darwin: 'mac', win32: 'win' }[platform as string] ?? 'lin')
document.documentElement.dataset.desktop = /kde/i.test(env.XDG_CURRENT_DESKTOP ?? '') ? 'kde' : 'gnome'
render(() => <Dock />, document.getElementById('app')!)
flush()
requestAnimationFrame(() => ipc.send('ui-ready'))
