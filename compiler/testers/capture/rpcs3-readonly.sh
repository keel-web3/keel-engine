#!/bin/sh
# Run one owned process with the local PS3 flash mounted read-only in a private namespace.
set -eu
if [ "$#" -lt 3 ]; then
  echo 'usage: rpcs3-readonly.sh /absolute/dev_flash /absolute/scratch command [args...]' >&2
  exit 2
fi
flash=$1
scratch=$2
shift 2
case "$flash" in /*) ;; *) echo 'dev_flash must be absolute' >&2; exit 2;; esac
case "$scratch" in /*) ;; *) echo 'scratch must be absolute' >&2; exit 2;; esac
if [ ! -f "$flash/vsh/module/vsh.self" ]; then
  echo 'owner-local dev_flash marker is unavailable' >&2
  exit 2
fi
mkdir -p "$scratch"
work=$(mktemp -d "$scratch/keel-rpcs3-XXXXXX")
trap 'rm -rf -- "$work"' EXIT HUP INT TERM
mkdir -p "$work/config/rpcs3" "$work/data" "$work/cache" "$work/flash" "$work/tmp"
python3 - "$work" <<'PY'
import json, pathlib, sys
root = pathlib.Path(sys.argv[1])
(root / 'config/rpcs3/vfs.yml').write_text('"/dev_flash/": ' + json.dumps(str(root / 'flash') + '/') + '\n')
PY
unshare -Urnm sh -c '
  set -eu
  flash=$1
  work=$2
  shift 2
  mount --bind "$flash" "$work/flash"
  mount -o remount,bind,ro "$work/flash"
  export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache" TMPDIR="$work/tmp"
  unset DISPLAY WAYLAND_DISPLAY
  exec "$@"
' sh "$flash" "$work" "$@"
