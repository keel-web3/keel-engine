#!/bin/sh
# Builds what's missing, then opens the Qt 6 test shell.
cd "$(dirname "$0")" || exit 1
[ -x build/viewport/keel-e0-viewport ] || node setup.mjs viewport || exit 1
[ -x build/qt/keel-e0-qt ] || node setup.mjs qt || exit 1
exec build/qt/keel-e0-qt
