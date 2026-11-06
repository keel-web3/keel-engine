#!/bin/sh
set -eu
if [ "$#" -ne 2 ]; then echo 'usage: test/rpcs3-readonly.sh /absolute/scratch /absolute/wrapper' >&2; exit 2; fi
root=$1
wrapper=$2
mkdir -p "$root/owner flash/vsh/module" "$root/scratch"
printf 'fixture\n' > "$root/owner flash/vsh/module/vsh.self"
"$wrapper" "$root/owner flash" "$root/scratch" sh -c '
  set -eu
  test -f "$XDG_CONFIG_HOME/rpcs3/vfs.yml"
  flash=${XDG_CONFIG_HOME%/config}/flash
  findmnt -n -o OPTIONS "$flash" | grep -Eq "(^|,)ro(,|$)"
  if touch "$flash/must-not-exist" 2>/dev/null; then exit 1; fi
'
test ! -e "$root/owner flash/must-not-exist"
test -z "$(ls -A "$root/scratch")"
set +e
"$wrapper" "$root/owner flash" "$root/scratch" sh -c 'exit 37'
rc=$?
set -e
[ "$rc" -eq 37 ]
test -z "$(ls -A "$root/scratch")"
if "$wrapper" "$root/missing" "$root/scratch" true > "$root/refusal.log" 2>&1; then exit 1; fi
grep -q 'owner-local dev_flash marker is unavailable' "$root/refusal.log"
printf '%s\n' 'RPCS3 private read-only VFS, space paths, child exit, refusal and cleanup pass'
