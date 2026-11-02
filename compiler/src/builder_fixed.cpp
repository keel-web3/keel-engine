// The fixed GPU builders. Each toolchain is on the PC, in WSL distro libdragon, so these are recipes for builder_early3d's
// send, make and bring back. Tools under /root/work/tools/fg are pinned: see compiler/testers/fixed-gpu-tools.sh.
#include "early3d.hpp"

namespace molten {

namespace {

const char* const kMakePsp = R"MK(TARGET = game
OBJS = game.o rt.o plat.o sheets.o
CFLAGS = -O2 -G0 -w
LIBS = -lpspgu -lm
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Molten
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
)MK";

const char* const kMakeCube = R"MK(P = /root/work/tools/fg/dkppc/opt/devkitpro
CC = $(P)/devkitPPC/bin/powerpc-eabi-gcc
OBJS = game.o rt.o plat.o sheets.o
CFLAGS = -Os -w -DGEKKO $(MACHINE) -mcpu=750 -meabi -mhard-float -I$(P)/libogc/include
game.elf: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -L$(P)/libogc/lib/$(DIR) $(LIBS) -lm -o $@
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
)MK";

const char* const kMake3ds = R"MK(P = /root/work/tools/t16/dkarm/root/opt/devkitpro
CC = $(P)/devkitARM/bin/arm-none-eabi-gcc
OBJS = game.o rt.o plat.o sheets.o vshader.o
ARCH = -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS = -O2 -w $(ARCH) -D__3DS__ -I$(P)/libctru/include -I.
game.3dsx: game.elf
	$(P)/tools/bin/3dsxtool game.elf game.3dsx
game.elf: $(OBJS)
	$(CC) -specs=3dsx.specs $(ARCH) $(OBJS) -L$(P)/libctru/lib -lcitro3d -lctru -lm -o $@
plat.o: vshader_shbin.h
vshader.shbin: vshader.v.pica
	$(P)/tools/bin/picasso -o $@ $<
vshader.s vshader_shbin.h: vshader.shbin
	$(P)/tools/bin/bin2s -H vshader_shbin.h $< > vshader.s
vshader.o: vshader.s
	$(CC) $(ARCH) -c $< -o $@
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
)MK";

const char* const kVshader = R"PICA(; The whole of this machine's shader use: turn a vertex, and pass its colour and texture place on.
.fvec projection[4], modelView[4]
.constf myconst(0.0, 1.0, -1.0, 0.0)
.alias ones myconst.yyyy
.out outpos position
.out outtc0 texcoord0
.out outclr color
.proc main
	mov r0.xyz, v0
	mov r0.w, ones
	dp4 r1.x, modelView[0], r0
	dp4 r1.y, modelView[1], r0
	dp4 r1.z, modelView[2], r0
	mov r1.w, ones
	dp4 outpos.x, projection[0], r1
	dp4 outpos.y, projection[1], r1
	dp4 outpos.z, projection[2], r1
	dp4 outpos.w, projection[3], r1
	mov outtc0, v1
	mov outclr, v2
	end
.end
)PICA";

}  // namespace

const char* fixed_builder_name(const std::string& builder) {
  if (builder == "pspdev") return "pspdev";
  if (builder == "libogc") return "devkitPPC and libogc";
  if (builder == "libctru") return "devkitARM and libctru";
  return nullptr;
}

Recipe fixed_recipe(const std::string& plat) {
  if (plat == "psp") {
    return {"Makefile", kMakePsp, "export PSPDEV=/root/work/tools/fg/pspdev PATH=/root/work/tools/fg/pspdev/bin:$PATH\nmake -j8 2>&1 | tail -30\n", "EBOOT.PBP", "game.elf", "/root/work/tools/fg/pspdev/bin/psp-size"};
  }
  if (plat == "gamecube") {
    return {"Makefile", kMakeCube, "make -j8 MACHINE=-mogc DIR=cube LIBS=-logc 2>&1 | tail -30\n", "game.elf", "game.elf", "/root/work/tools/fg/dkppc/opt/devkitpro/devkitPPC/bin/powerpc-eabi-size"};
  }
  if (plat == "wii") {
    return {"Makefile", kMakeCube, "make -j8 MACHINE='-mrvl -DHW_RVL' DIR=wii 'LIBS=-lwiiuse -lbte -logc' 2>&1 | tail -30\n", "game.elf", "game.elf", "/root/work/tools/fg/dkppc/opt/devkitpro/devkitPPC/bin/powerpc-eabi-size"};
  }
  if (plat == "3ds" || plat == "new3ds") {
    return {"Makefile", kMake3ds, "export PATH=/root/work/tools/t16/dkarm/root/opt/devkitpro/tools/bin:$PATH\nmake -j8 2>&1 | tail -30\n", "game.3dsx", "game.elf", "/root/work/tools/t16/dkarm/root/opt/devkitpro/devkitARM/bin/arm-none-eabi-size"};
  }
  return {"", "", "", "", "", ""};
}

std::vector<std::pair<std::string, std::string>> fixed_files(const std::string& plat) {
  if (plat == "3ds" || plat == "new3ds") return {{"vshader.v.pica", kVshader}};
  return {};
}

std::string fixed_defines(const std::string& plat) {
  // PLAT_LINES turns a frame's time into the scanlines the gate counts, for machines with no scanline counter to read.
  if (plat == "psp") return "#define PLAT_W 480\n#define PLAT_H 272\n#define PLAT_FOCAL 194\n#define PLAT_LINES 286\n";
  if (plat == "gamecube" || plat == "wii") return "#define PLAT_W 640\n#define PLAT_H 480\n#define PLAT_FOCAL 342\n#define PLAT_LINES 262\n";
  if (plat == "3ds" || plat == "new3ds") return "#define PLAT_W 400\n#define PLAT_H 240\n#define PLAT_FOCAL 171\n#define PLAT_LINES 240\n";
  return "";
}

std::string fixed_plat_source(const std::string& plat) {
  std::string shared = kFixedShared;
  if (plat == "psp") return shared + kPlatPsp;
  if (plat == "gamecube" || plat == "wii") return shared + kPlatCube;
  if (plat == "3ds" || plat == "new3ds") return (plat == "new3ds" ? std::string("#define PLAT_NEW 1\n") : std::string()) + shared + kPlat3ds;
  return "";
}

}  // namespace molten
