import { flush } from 'weft'
import { render } from 'weft/dom'
import { setDial } from '@weft/warp'
import { Dock } from './App'
import { ipc, nodeRequire } from './store'
import './theme.css'
import './look.css'

setDial('density', 'compact')
document.documentElement.dataset.os = { darwin: 'mac', win32: 'win' }[nodeRequire('node:process').platform as string] ?? 'lin'
render(() => <Dock />, document.getElementById('app')!)
flush()
requestAnimationFrame(() => ipc.send('ui-ready'))
