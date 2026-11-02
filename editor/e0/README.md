# E0 test shells

[private] The two shells for the look test. Same stand-in viewport and same panels in each. Results are in [E0-RESULTS.md](../../docs/editor/E0-RESULTS.md).

## Open them

On the Mac, from this folder. The first run builds what's missing, which takes a few minutes and needs Qt, CMake and Node.

```bash
./run-electron.sh
```

```bash
./run-qt.sh
```

On the Windows PC, double-click these in `C:\Users\chadk\work\editor-e0`:

- `run-electron.cmd`
- `run-qt.cmd`

The Windows folder is a copy that's already built. Its page was built on the Mac, since Weft's compiler is Mac only.

## What to compare

Spend ten minutes in each, then swap.

1. **Text and spacing:** does it look like KEEL Studio? Is it easy to read at this density?
2. **Inspector:** change values, then undo. Does it feel direct?
3. **Dock:** drag a divider slowly and quickly. Do you see a gap around the viewport? Drag tabs onto panes, the viewport and window edges. In Electron, double-click a tab or drag it outside the window to float it, and double-click again or close the window to bring it back. Lock other tabs into a floating window, drag it by its title bar to lock it back in, and do all of this with the viewport too.
4. **Menu over the viewport:** open a dropdown across the picture.
5. **Long list and tree:** scroll fast.
6. **Graph:** pan and zoom.
7. **Timeline:** scrub it.
8. **Viewport:** click in the picture. Does it react at once?
9. **Kill test:** force quit `keel-e0-viewport`. The picture should come back and your edit should stay.
10. **Overall:** which one would you rather work in all day? This is the question that matters.

## Rerun the gates

| What | Where |
| --- | --- |
| All Mac gates | `gates/mac-all.sh` |
| Licence report | `gates/licence.sh` |
| Windows | `gates/win-all.ps1`, `gates/win-more.ps1`, `gates/win-latency-2.ps1`, run in the desktop session |
| Linux | `gates/linux.Dockerfile`, `gates/linux-run.sh` |
| Agent tasks | `gates/agent-setup.sh`, `gates/agent-tasks.md` |

The Weft copy is pinned in `setup.mjs`.
