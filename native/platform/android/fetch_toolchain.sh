#!/bin/sh
# The two pinned pieces the Android SDK doesn't bring: SDL's source, and the Vulkan validation layer for debug builds.
set -eu
cache=$HOME/.cache/keel-toolchains
mkdir -p "$cache"
cd "$cache"
get() { # URL FILE SHA256
  [ -f "$2" ] || curl -fsSL -o "$2" "$1"
  echo "$3  $2" | shasum -a 256 -c -
}
get https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz SDL3-3.4.18.tar.gz 9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
[ -d SDL3-3.4.18 ] || tar xzf SDL3-3.4.18.tar.gz
mkdir -p vvl-1.4.363.0
get https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/vulkan-sdk-1.4.363.0/android-binaries-1.4.363.0.zip vvl-1.4.363.0/a.zip 9a3b8e32cb3330406dd4f3651594201635baee4528da8e2a5300e4f55e1a9cc7
(cd vvl-1.4.363.0 && unzip -qo a.zip)
