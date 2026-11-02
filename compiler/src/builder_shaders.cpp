// The early shaders builders. Each toolchain is on the PC, in WSL distro libdragon, so these are recipes for builder_early3d's
// send, make and bring back. Tools under /root/work/tools/es are pinned: see compiler/testers/early-shaders-tools.sh.
#include "early3d.hpp"

namespace molten {

namespace {

const char* const kMakeWiiu = R"MK(export DEVKITPRO = /root/work/tools/fg/dkppc/opt/devkitpro
P = $(DEVKITPRO)
CC = $(P)/devkitPPC/bin/powerpc-eabi-gcc
LATTE = /root/work/tools/es/decaf/build/obj/latte-assembler
OBJS = game.o rt.o plat.o sheets.o shaders.o
ARCH = -DESPRESSO -mcpu=750 -meabi -mhard-float
CFLAGS = -O2 -w -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types $(ARCH) -D__WIIU__ -D__WUT__ -I$(P)/wut/include -I.
game.rpx: game.elf
	$(P)/tools/bin/elf2rpl game.elf game.rpx
game.elf: $(OBJS)
	$(CC) -specs=$(P)/wut/share/wut.specs $(ARCH) $(OBJS) -L$(P)/wut/lib -lwut -lm -o $@
plat.o: shaders_gsh.h
solid.gsh: solid.vsh solid.psh
	$(LATTE) assemble --vsh=solid.vsh --psh=solid.psh $@
sprite.gsh: sprite.vsh sprite.psh
	$(LATTE) assemble --vsh=sprite.vsh --psh=sprite.psh $@
shaders.s shaders_gsh.h: solid.gsh sprite.gsh
	$(P)/tools/bin/bin2s -a 64 -H shaders_gsh.h solid.gsh sprite.gsh | grep -v GNU-stack > shaders.s
shaders.o: shaders.s
	$(CC) $(ARCH) -c $< -o $@
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
)MK";


const char* const kMakePs3 = R"MK(export PS3DEV = /root/work/tools/es/ps3dev
export PSL1GHT = $(PS3DEV)
export PATH := $(PS3DEV)/bin:$(PS3DEV)/ppu/bin:$(PATH)
CC = ppu-gcc
SHELL = /bin/bash
.SHELLFLAGS = -o pipefail -c
OBJS = game.o rt.o plat.o sheets.o solid_v.vpo.o solid_p.fpo.o sprite_v.vpo.o sprite_p.fpo.o
CFLAGS = -O2 -w -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types -mcpu=cell -mhard-float -I$(PSL1GHT)/ppu/include -I$(PSL1GHT)/ppu/include/simdmath -I.
LIBS = -lrsx -lgcm_sys -lio -lsysutil -lrt -llv2 -lm
all: game.self EBOOT.BIN
game.elf: $(OBJS)
	$(CC) -mcpu=cell -mhard-float $(OBJS) -L$(PSL1GHT)/ppu/lib $(LIBS) -o $@
game.self: game.elf
	ppu-strip game.elf -o game.stripped.elf
	sprxlinker game.stripped.elf
	make_self game.stripped.elf game.self
EBOOT.BIN: game.self
	make_self_npdrm game.stripped.elf EBOOT.BIN UP0001-MOLTEN001_00-0000000000000000 > /dev/null
plat.o: solid_v.vpo.o solid_p.fpo.o sprite_v.vpo.o sprite_p.fpo.o
# One Cg source, four entry points: cgcomp builds each program of the set from shaders.cg.
solid_v.vpo: shaders.cg
	cgcomp -v -e solid_v shaders.cg $@
sprite_v.vpo: shaders.cg
	cgcomp -v -e sprite_v shaders.cg $@
solid_p.fpo: shaders.cg
	cgcomp -f -e solid_p shaders.cg $@
sprite_p.fpo: shaders.cg
	cgcomp -f -e sprite_p shaders.cg $@
%.vpo.o: %.vpo
	bin2s -a 64 $< | ppu-as -o $@
	n=$$(echo $< | tr . _); printf 'extern const u8 %s[];\nextern const u8 %s_end[];\nextern const u32 %s_size;\n' $$n $$n $$n > $$n.h
%.fpo.o: %.fpo
	bin2s -a 64 $< | ppu-as -o $@
	n=$$(echo $< | tr . _); printf 'extern const u8 %s[];\nextern const u8 %s_end[];\nextern const u32 %s_size;\n' $$n $$n $$n > $$n.h
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
)MK";

// The Xbox 360's four programs come from Molten's own assembler (xenos_asm.cpp) as solid_v.vsu, solid_p.psu, sprite_v.vsu
// and sprite_p.psu in the build folder, beside their source in .xe files. The same objects build twice: game.elf32 for
// XeLL, and game.xex for the 360's own loader (runtime_xex.cpp), which compiles libxenon's xe.c from the pinned tree with
// two changes: Xe_pAlloc's physical address for the kernel's 64 KB-page heap, and Xe_Init left to xex.c. Xe_Sync's wait
// is also lengthened, since an emulator's first frames can take far longer than hardware's.
const char* const kMakeXenon = R"MK(export DEVKITXENON = /root/work/tools/es/xenon
X = $(DEVKITXENON)
CC = $(X)/bin/xenon-gcc
SHELL = /bin/bash
.SHELLFLAGS = -o pipefail -c
BIN2S = /root/work/tools/fg/dkppc/opt/devkitpro/tools/bin/bin2s
MACHDEP = -DXENON -m32 -maltivec -fno-pic -mpowerpc64 -mhard-float
CFLAGS = -O2 -w -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types $(MACHDEP) -I$(X)/usr/include -I.
OBJS = game.o rt.o plat.o sheets.o
SET = solid_v_vsu solid_p_psu sprite_v_vsu sprite_p_psu
all: game.elf32
$(SET:%=%.h):
	printf 'extern const u8 %s[];\nextern const u8 %s_end[];\nextern const u32 %s_size;\n' $(@:.h=) $(@:.h=) $(@:.h=) > $@
plat.o: $(SET:%=%.h)
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
%_vsu.o: %.vsu
	$(BIN2S) -a 32 $< | $(X)/bin/xenon-as -a32 -o $@
%_psu.o: %.psu
	$(BIN2S) -a 32 $< | $(X)/bin/xenon-as -a32 -o $@
game.elf: $(OBJS) $(SET:%=%.o)
	$(CC) $^ -g $(MACHDEP) -Wl,--gc-sections -L$(X)/xenon/lib/32 -L$(X)/usr/lib -lxenon -lm -n -T $(X)/app.lds -o $@
game.elf32: game.elf
	$(X)/bin/xenon-objcopy -O elf32-powerpc --adjust-vma 0x80000000 $< $@
	$(X)/bin/xenon-strip $@
XE = /root/work/tools/es/libxenon/libxenon/drivers/xenos
XFLAGS = $(CFLAGS) -DKEEL_XEX -msdata=none -G0 -mno-multiple -mno-string -ffunction-sections -fdata-sections
XOBJS = game.x.o rt.x.o plat.x.o sheets.x.o xex.x.o xe_xex.x.o imports.x.o
all: game.xex
xe_xex.c: $(XE)/xe.c
	sed -e 's/(u32) r &~ 0x80000000/(u32) r \& 0x1FFFFFFF/' -e 's/^void Xe_Init(struct XenosDevice \*xe)$$/void Xe_Init_hw(struct XenosDevice *xe)/' -e 's/int timeout = 1<<24;/int timeout = 1<<30;/' $< > $@
	grep -q '(u32) r & 0x1FFFFFFF' $@ && grep -q '^void Xe_Init_hw' $@
plat.x.o: $(SET:%=%.h)
xe_xex.x.o: xe_xex.c
	$(CC) $(XFLAGS) -I$(XE) -c $< -o $@
imports.x.o: imports.S
	$(CC) -m32 -c $< -o $@
%.x.o: %.c
	$(CC) $(XFLAGS) -c $< -o $@
game.xex.elf: $(XOBJS) $(SET:%=%.o) xex.lds
	$(CC) -m32 -mhard-float -nostartfiles -T xex.lds -Wl,--gc-sections -Wl,-Map=game.xex.map $(XOBJS) $(SET:%=%.o) -L$(X)/xenon/lib/32 -lc -lm -lnosys -lgcc -o $@
elf2xex: elf2xex.c
	gcc -O2 -o $@ $<
game.xex: game.xex.elf elf2xex
	./elf2xex game.xex.elf $@
)MK";

}  // namespace

const char* shader_builder_name(const std::string& builder) {
  if (builder == "wut") return "devkitPPC and wut";
  if (builder == "psl1ght") return "PSL1GHT";
  if (builder == "libxenon") return "libxenon";
  return nullptr;
}

Recipe shader_recipe(const std::string& plat) {
  if (plat == "wiiu") {
    return {"Makefile", kMakeWiiu, "make -j8 2>&1 | tail -30\n", "game.rpx", "game.elf", "/root/work/tools/fg/dkppc/opt/devkitpro/devkitPPC/bin/powerpc-eabi-size"};
  }
  if (plat == "ps3") {
    return {"Makefile", kMakePs3, "make -j8 2>&1 | tail -30\n", "game.self", "game.elf", "/root/work/tools/es/ps3dev/ppu/bin/ppu-size", "EBOOT.BIN"};
  }
  if (plat == "xbox360") {
    // The .xex is the image. The XeLL ELF and its unstripped copy come back too, for checking headers and symbols.
    return {"Makefile", kMakeXenon, "make -j8 2>&1 | tail -30\n", "game.xex", "game.xex.elf", "/root/work/tools/es/xenon/bin/xenon-size", "game.elf32 game.elf"};
  }
  return {"", "", "", "", "", ""};
}

std::vector<std::pair<std::string, std::string>> shader_files(const std::string& plat) {
  // The source goes with every build, so the image's folder shows what its shaders were made from.
  if (plat == "wiiu") return {{"shaders.cg", kShaderSource}, {"solid.vsh", kLatteSolidV}, {"solid.psh", kLatteSolidP}, {"sprite.vsh", kLatteSpriteV}, {"sprite.psh", kLatteSpriteP}};
  if (plat == "ps3") return {{"shaders.cg", kShaderSource}};
  if (plat == "xbox360") {
    std::vector<std::pair<std::string, std::string>> files = {{"shaders.cg", kShaderSource}, {"xex.c", kXexGlue}, {"imports.S", kXexImports}, {"xex.lds", kXexLink}, {"elf2xex.c", kElf2Xex}};
    const std::pair<const char*, const char*> set[] = {{"solid_v", kXenosSolidV}, {"solid_p", kXenosSolidP}, {"sprite_v", kXenosSpriteV}, {"sprite_p", kXenosSpriteP}};
    for (const auto& [name, source] : set) {
      std::string error, binary = xenos_assemble(source, error);
      std::string base = name, ext = base.back() == 'v' ? ".vsu" : ".psu";
      files.emplace_back(base + ".xe", source);
      // A program that doesn't assemble is a fault in Molten; leaving its file out stops the build at make.
      if (!binary.empty()) files.emplace_back(base + ext, binary);
    }
    return files;
  }
  return {};
}

std::string shader_defines(const std::string& plat) {
  // Each draws an 854 by 480 screen, which the console scales to its own buffer, with a 480-line console's focal length.
  if (plat == "wiiu" || plat == "ps3" || plat == "xbox360") return "#define PLAT_W 854\n#define PLAT_H 480\n#define PLAT_FOCAL 342\n#define PLAT_LINES 262\n";
  return "";
}

std::string shader_plat_source(const std::string& plat) {
  if (plat == "wiiu") return std::string(kFixedShared) + kPlatWiiu;
  if (plat == "ps3") return std::string(kFixedShared) + kPlatPs3;
  if (plat == "xbox360") return std::string(kFixedShared) + kPlatXenon;
  return "";
}

}  // namespace molten
