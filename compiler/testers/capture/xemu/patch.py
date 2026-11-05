#!/usr/bin/env python3
"""Patch an owned, pinned xemu source copy for opt-in texture readback."""
import pathlib
import sys

if len(sys.argv) != 2:
    raise SystemExit('usage: patch.py OWNED_XEMU_SOURCE')
root = pathlib.Path(sys.argv[1])
path = root / 'ui/xemu.c'
text = path.read_text()
anchor = 'static void gl_render_frame(struct xemu_console *scon)\n'
call = '    xemu_snapshots_set_framebuffer_texture(tex, flip_required);'
if text.count(anchor) != 1 or text.count(call) != 1 or 'keel_capture_texture' in text:
    raise SystemExit('xemu source is stale or already patched')
header = pathlib.Path(__file__).with_name('capture-hook.h').read_text()
path.write_text(text.replace(anchor, header + '\n' + anchor).replace(
    call, '    keel_capture_texture(tex, flip_required);\n' + call))
