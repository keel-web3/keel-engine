#!/bin/bash
# Run only on yuna, from one owned source staging root. No background workers or global cache output.
set -euo pipefail
export PATH=/opt/homebrew/bin:$PATH
cd "$(dirname "$0")/../../.."
if [ "$(hostname -s)" != MacBook-Pro-3 ] || [ "$(id -un)" != chad ]; then
  echo 'Refused: E4 T01 builds and suites run on yuna-mbp only.' >&2
  exit 2
fi
uptime
available=$(df -Pk . | awk 'NR==2 {print $4}')
# Set this only after the owner grants E4 its own storage allowance. It is never inferred from another sprint.
allowance_mib=${E4_T01_STORAGE_ALLOWANCE_MIB:-0}
if [ "$available" -lt 524288 ]; then
  echo "Refused: ${available} KiB cannot fit the owned 512 MiB peak." >&2
  exit 2
fi
if [ "$available" -lt 31457280 ] && [ "$allowance_mib" -lt 512 ]; then
  echo "Refused: yuna has ${available} KiB available; E4 needs at least 31457280 KiB or an explicit E4 owner allowance." >&2
  exit 2
fi
echo "E4 storage preflight: available=${available}KiB explicit_allowance=${allowance_mib}MiB peak<=512MiB"
load=$(sysctl -n vm.loadavg | awk '{print $2}')
if ! awk -v load="$load" 'BEGIN {exit !(load <= 40)}'; then
  echo "Refused: yuna load ${load} exceeds 40." >&2
  exit 2
fi
# Peak estimate: compiler plus four small generated fixture builds and isolated run cache, below 512 MiB.
run_root=$(mktemp -d "$PWD/compiler/build-e4-t01.XXXXXX")
trap 'rc=$?; rm -rf "$run_root"; df -k .; exit "$rc"' EXIT
mkdir -p "$run_root/tmp" "$run_root/activity"
export TMPDIR="$run_root/tmp/"
export KEEL_ACTIVITY_DIR="$run_root/activity"
export KEEL_JOBS=2
export CMAKE_BUILD_PARALLEL_LEVEL=2
unset KEEL_PRIVATE_DIR
./compiler/build.sh
for code in MOL1601 MOL1602 MOL1603; do
  node compiler/test/run.mjs --bin "$PWD/compiler/build/molten" --only "$code"
done
node compiler/test/behaviours/run.mjs --bin "$PWD/compiler/build/molten" --root "$run_root/focused"
shasum -a 256 compiler/build/molten
