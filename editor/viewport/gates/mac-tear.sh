#!/bin/sh
# The E3 tear gate on Mac. Leaves the recording in <outdir>. [private]
cd "$(dirname "$0")/../.." || exit 1
out=$1; mkdir -p "$out" viewport/build/gates
swiftc -O viewport/gates/mac-tear.swift -o viewport/build/gates/mac-tear || exit 1
cd shell
KEEL_GATE_TEAR=$PWD/../viewport/build/gates/mac-tear KEEL_GATE_TEAR_ARGS="[\"KEEL\",\"16\",\"$out/tear.mp4\"]" npx playwright test test/tear.spec.mjs --reporter=line
