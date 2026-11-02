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
// and sprite_p.psu in the build folder, beside their source in .xe files.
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
    // The unstripped ELF comes back too, for checking the image's headers and symbols.
    return {"Makefile", kMakeXenon, "make -j8 2>&1 | tail -30\n", "game.elf32", "game.elf", "/root/work/tools/es/xenon/bin/xenon-size", "game.elf"};
  }
  return {"", "", "", "", "", ""};
}

std::vector<std::pair<std::string, std::string>> shader_files(const std::string& plat) {
  // The source goes with every build, so the image's folder shows what its shaders were made from.
  if (plat == "wiiu") return {{"shaders.cg", kShaderSource}, {"solid.vsh", kLatteSolidV}, {"solid.psh", kLatteSolidP}, {"sprite.vsh", kLatteSpriteV}, {"sprite.psh", kLatteSpriteP}};
  if (plat == "ps3") return {{"shaders.cg", kShaderSource}};
  if (plat == "xbox360") {
    std::vector<std::pair<std::string, std::string>> files = {{"shaders.cg", kShaderSource}};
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
