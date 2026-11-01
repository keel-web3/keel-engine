#!/bin/sh
# The GBC gate, on the shared gate. Usage: compiler/test/gbc_gate.sh ENTRY REPLAY OUT_DIR [SCREENSHOT_FRAMES...]
exec sh "$(dirname "$0")/replay_gate.sh" gbc "$@"
