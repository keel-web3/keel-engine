import { flush } from 'weft'
import { render } from 'weft/dom'
import { setDial } from '@weft/warp'
import { Dock } from './App'
import { ipc } from './store'
import './theme.css'

setDial('density', 'compact')
render(() => <Dock />, document.getElementById('app')!)
flush()
requestAnimationFrame(() => ipc.send('ui-ready'))
