#!/bin/bash
# The Xbox 360 checks that need no console or emulator, run on the PC (WSL distro libdragon) against a build folder:
#   check.sh BUILD_DIR OUT_DIR
# BUILD_DIR is `molten build --target xbox360`'s folder: game.elf32, game.elf and the four .vsu/.psu files.
#
# 1. check.py loads each program as libxenon does, checks its fields and sizes, and runs it with a small interpreter
#    against what its Cg computes. It first runs libxenon's cube example shaders, from the Microsoft compiler, the same way.
# 2. Mesa's freedreno disassembler, which was written apart from Molten for Adreno 2xx (Xenos's sibling, same
#    microcode), lists each program; NVIDIA's cgc lists the same Cg entry compiled for Direct3D 9 (vs_3_0 / ps_3_0).
# 3. The image: its ELF header and load segment beside libxenon's own cube example built by the same toolchain, its
#    entry point, and the four programs' bytes inside it.
set -euo pipefail
BUILD=$(realpath "$1")
OUT=$(realpath -m "$2")
HERE=$(cd "$(dirname "$0")" && pwd)
X=/root/work/tools/es/xenon
LIBXENON=/root/work/tools/es/libxenon
MESA_SHA=5954a3a36fe10094ca346534c374cb62b4655ce0
MESA=/root/work/tools/es/mesa-a2xx/$MESA_SHA
mkdir -p "$OUT"

if [ ! -x "$MESA/xenos-disasm" ]; then
  mkdir -p "$MESA"
  for f in disasm-a2xx.c instr-a2xx.h; do
    curl -sfL "https://gitlab.freedesktop.org/mesa/mesa/-/raw/$MESA_SHA/src/freedreno/ir2/$f" -o "$MESA/$f"
  done
  gcc -O1 -w -I"$HERE/mesa" -I"$MESA" "$HERE/mesa/main.c" "$MESA/disasm-a2xx.c" -o "$MESA/xenos-disasm"
fi

echo "== 1. libxenon's loader and an interpreter"
python3 -I "$HERE/check.py" "$BUILD" "$LIBXENON/devkitxenon/examples/xenon/graphics/cube/files" "$OUT"

echo
echo "== 2. Mesa's disassembler on the patched microcode, and cgc's Direct3D 9 build of the same Cg"
for p in solid_v_vsu:vs:solid_v:vs_3_0 solid_p_psu:ps:solid_p:ps_3_0 sprite_v_vsu:vs:sprite_v:vs_3_0 sprite_p_psu:ps:sprite_p:ps_3_0 cube_vs:vs:: cube_ps:ps::; do
  IFS=: read -r name kind entry profile <<< "$p"
  "$MESA/xenos-disasm" "$kind" "$OUT/$name.le" > "$OUT/$name.dis"
  echo "-- $name"
  cat "$OUT/$name.dis"
  if [ -n "$entry" ]; then
    cgc -quiet -profile "$profile" -entry "$entry" "$BUILD/shaders.cg" -o "$OUT/$entry.$profile" > /dev/null
    echo "   cgc $profile:"
    grep -v '^//' "$OUT/$entry.$profile" | sed 's/^/     /'
  fi
done

echo
echo "== 3. The image"
CUBE="$OUT/control/cube"  # the example's Makefile names its image after its folder
if [ ! -f "$CUBE/cube.elf32" ]; then
  rm -rf "$CUBE"
  mkdir -p "$OUT/control"
  cp -r "$LIBXENON/devkitxenon/examples/xenon/graphics/cube" "$CUBE"
  (export DEVKITXENON=$X PATH=$X/bin:/root/work/tools/fg/dkppc/opt/devkitpro/tools/bin:$PATH; make -C "$CUBE" > "$CUBE.log" 2>&1)
fi
for elf in "$BUILD/game.elf32" "$CUBE/cube.elf32"; do
  echo "-- $(basename "$elf")"
  "$X/bin/xenon-readelf" -h -l "$elf" | grep -E 'Class|Data:|Type:|Machine|Entry|LOAD|Number of program'
done
python3 -I - "$BUILD" "$X/bin/xenon-nm" <<'PY'
import struct, subprocess, sys
build, nm = sys.argv[1], sys.argv[2]
fails = []
def check(c, what):
    print(("ok    " if c else "FAIL  ") + what)
    if not c: fails.append(what)
img = open(f"{build}/game.elf32", "rb").read()
check(img[:4] == b"\x7fELF" and img[4] == 1 and img[5] == 2, "game.elf32 is a 32-bit big-endian ELF")
etype, machine, version, entry, phoff = struct.unpack_from(">HHIII", img, 16)
phentsize, phnum = struct.unpack_from(">HH", img, 42)
check(etype == 2 and machine == 20, "game.elf32 is an executable for PowerPC (machine 20)")
loads = []
for i in range(phnum):
    p_type, off, vaddr, paddr, filesz, memsz, flags, align = struct.unpack_from(">IIIIIIII", img, phoff + i * phentsize)
    if p_type == 1: loads.append((off, vaddr, paddr, filesz, memsz))
check(len(loads) == 1, f"one load segment: {loads}")
off, vaddr, paddr, filesz, memsz = loads[0]
check(vaddr == 0 and paddr == 0 and off + filesz <= len(img), "it loads at 0, as libxenon's .elf32 rule makes it, and its bytes are all in the file")
syms = {}
for line in subprocess.run([nm, f"{build}/game.elf"], capture_output=True, text=True, check=True).stdout.splitlines():
    parts = line.split()
    if len(parts) == 3: syms[parts[2]] = int(parts[0], 16)
check(entry == (syms["_start"] - 0x80000000) & 0xFFFFFFFF, f"the entry point {entry:#x} is _start {syms['_start']:#x} moved down by 0x80000000")
check(memsz < 512 * 1024 * 1024 // 2, f"it takes {memsz} bytes of the console's 512 MB, with its bss")
for name in ("solid_v.vsu", "solid_p.psu", "sprite_v.vsu", "sprite_p.psu"):
    sym = name.replace(".", "_")
    data = open(f"{build}/{name}", "rb").read()
    at = syms[sym] - 0x80000000 - vaddr
    inside = img[off + at: off + at + len(data)]
    check(syms[sym + "_end"] - syms[sym] == len(data) and inside == data and syms[sym] % 4 == 0,
          f"{name}: its {len(data)} bytes are in the image at {syms[sym]:#x}, word-aligned")
if fails:
    print(f"{len(fails)} failed"); sys.exit(1)
print("image checks passed")
PY
