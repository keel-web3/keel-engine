import { Button, Select, Switch } from '@weft/warp'
import { materials } from '../../shared/fixture.mjs'
import { current, history, opSet, redo, undo, type Obj } from './store'

function NumberField({ label, field, step = 0.01 }: { label: string; field: keyof Obj; step?: number }) {
  return (
    <label class="irow">
      <span>{label}</span>
      <input class="num" type="number" step={step} aria-label={label} value={String(current.value[field])} onChange={(e: any) => opSet(current.value.id, field, Number(e.currentTarget.value))} />
    </label>
  )
}

const materialOptions = materials.map((m: string) => ({ value: m, label: m }))

export function Inspector() {
  return (
    <div class="pb inspector" data-testid="Inspector">
      <div class="path mono">{current.value.part}</div>
      <div class="sec">Transform</div>
      <NumberField label="X" field="x" />
      <NumberField label="Y" field="y" />
      <NumberField label="Width" field="w" />
      <NumberField label="Height" field="h" />
      <NumberField label="Rotate" field="rot" step={1} />
      <div class="sec">Look</div>
      <label class="irow">
        <span>Colour</span>
        <input class="swatch" type="color" aria-label="Colour" value={current.value.color} onInput={(e: any) => opSet(current.value.id, 'color', e.currentTarget.value)} />
      </label>
      <div class="irow">
        <span>Material</span>
        <Select label="Material" value={current.value.material} options={materialOptions} onChange={(e: any) => opSet(current.value.id, 'material', e.currentTarget.value)} size="sm" />
      </div>
      <div class="irow">
        <span>Visible</span>
        <Switch checked={current.value.visible} aria-label="Visible" onChange={(e: any) => opSet(current.value.id, 'visible', e.currentTarget.checked)} size="sm" />
      </div>
      <div class="acts">
        <Button emphasis="frame" size="sm" disabled={history.value.undo === 0} onClick={undo}>Undo</Button>
        <Button emphasis="frame" size="sm" disabled={history.value.redo === 0} onClick={redo}>Redo</Button>
      </div>
    </div>
  )
}
