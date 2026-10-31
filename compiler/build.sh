#!/bin/sh
# Builds the compiler with one clang++ line. Output stays in compiler/build/.
set -eu
cd "$(dirname "$0")"
mkdir -p build
clang++ -std=c++20 -O1 -Wall -Wextra -Wpedantic -ffile-prefix-map="$PWD"=. src/*.cpp -o build/molten
