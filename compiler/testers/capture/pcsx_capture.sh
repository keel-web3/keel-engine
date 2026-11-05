#!/bin/sh
# The wrapper is an opt-in versioned protocol; exec replaces it with the owned emulator process.
set -eu
if [ "${1:-}" = --keel-capture-version ]; then echo keel-pcsx-capture@1; exit 0; fi
rom=$1; dir=$2; emulator=$3; boot=$4
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
mkdir -p "$dir/config"
export HOME="$dir/config" XDG_CONFIG_HOME="$dir/config" XDG_DATA_HOME="$dir/config"
exec "$emulator" -no-ui -testmode -safe -noupdate -portable "$dir/config" -softgpu -no-softgputhreaded -bios "$boot" -run -loadexe "$rom" -dofile "$dir/capture-config.lua" -dofile "$here/pcsx_capture.lua" -stdout
