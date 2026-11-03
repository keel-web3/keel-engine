// The one dialog part. Its buttons follow the system's order. Open and save use the system's own dialogs. [private]
import { onMount } from 'weft'
import { render } from 'weft/dom'
import { Button } from '@weft/warp'
import { popover } from './popover'

/** Mac and GNOME put OK on the right, Windows and KDE on the left. */
export function buttonOrder(root: HTMLElement = document.documentElement) {
  const { os, desktop } = root.dataset
  return os === 'win' || (os === 'lin' && desktop === 'kde') ? (['ok', 'cancel'] as const) : (['cancel', 'ok'] as const)
}

type Props = { title: string; ok?: string; cancel?: string; onOk: () => void; onCancel: () => void; children?: any }

export function Dialog({ title, ok = 'OK', cancel = 'Cancel', onOk, onCancel, children }: Props) {
  let form: HTMLFormElement | undefined
  onMount(() => {
    const first = form!.querySelector<HTMLElement>('input') ?? form!.querySelector<HTMLElement>('button[type=submit]')
    first?.focus()
  })
  const key = (e: KeyboardEvent) => { if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); onCancel() } }
  return (
    <form class="dlg" ref={form} role="dialog" aria-modal="true" aria-label={title} onKeyDown={key} onSubmit={(e: Event) => { e.preventDefault(); onOk() }}>
      <h2>{title}</h2>
      <div class="dlg-body">{children}</div>
      <div class="dlg-buttons" data-testid="dialog-buttons">
        {buttonOrder().map((b) => (
          <span key={b} class="dlg-slot">
            {b === 'ok'
              ? <Button emphasis="frame" size="sm" tone="accent" class="btn pri" type="submit" data-testid="dialog-ok">{ok}</Button>
              : <Button emphasis="frame" size="sm" class="btn" type="button" data-testid="dialog-cancel" onClick={onCancel}>{cancel}</Button>}
          </span>
        ))}
      </div>
    </form>
  )
}

/** Shows any content in the dialog. Resolves true for OK, false for Cancel or closing it. */
export function showDialog(p: { title: string; ok?: string; cancel?: string; height?: number; body?: () => any; check?: () => boolean }) {
  return new Promise<boolean>((resolve) => {
    let answer = false
    popover(380, p.height ?? 170, 120, (host, close) => {
      const finish = (yes: boolean) => { if (yes && p.check && !p.check()) return; answer = yes; close() }
      const stop = render(() => <Dialog title={p.title} ok={p.ok} cancel={p.cancel} onOk={() => finish(true)} onCancel={() => finish(false)}>{p.body?.()}</Dialog>, host)
      return () => { (stop as any)?.(); resolve(answer) }
    })
  })
}

export const confirmDialog = (title: string, text: string, ok = 'OK') => showDialog({ title, ok, body: () => <p>{text}</p> })

/** Asks for a line of text. Resolves null when cancelled. */
export async function askText(title: string, label: string, valid: (s: string) => boolean, text = '') {
  let input: HTMLInputElement | undefined
  let value = text
  const yes = await showDialog({
    title,
    body: () => <label class="dlg-field">{label}<input ref={input} value={text} data-testid="dialog-input" /></label>,
    check: () => {
      value = input!.value.trim()
      const good = valid(value)
      input!.setAttribute('aria-invalid', String(!good))
      return good
    },
  })
  return yes ? value : null
}
