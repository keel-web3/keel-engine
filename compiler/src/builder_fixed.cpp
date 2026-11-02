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

const char* const kMakeDc = R"MK(TARGET = game.elf
OBJS = game.o rt.o plat.o sheets.o
KOS_CFLAGS += -O2 -w -I.
all: $(TARGET)
include $(KOS_BASE)/Makefile.rules
$(TARGET): $(OBJS)
	kos-cc -o $@ $(OBJS) -lm
)MK";

const char* const kMakePs2 = R"MK(EE_BIN = game.elf
EE_OBJS = game.o rt.o plat.o sheets.o
EE_CFLAGS += -O2 -w -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types -I$(GSKIT)/include -I.
EE_LDFLAGS += -L$(GSKIT)/lib
EE_LIBS = -lgskit -ldmakit -lpad -lpatches -lm
all: $(EE_BIN)
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
)MK";

const char* const kMakeXbox = R"MK(XBE_TITLE = Molten
GEN_XISO = game.iso
SRCS = $(CURDIR)/game.c $(CURDIR)/rt.c $(CURDIR)/plat.c $(CURDIR)/sheets.c
SHADER_OBJS = ps.inl vs.inl
NXDK_DIR = /root/work/tools/fg/nxdk
NXDK_SDL = y
CFLAGS += -O2 -w -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types
include $(NXDK_DIR)/Makefile
)MK";

const char* const kXboxVs = R"CG(struct vIn {
	float4 color    : DIFFUSE;
	float4 position : POSITION;
};

struct vOut {
	float4 col : COLOR;
	float4 pos : POSITION;
};

vOut main(vIn I, uniform float4x4 m_viewport)
{
	vOut   result;
	float4 position;

	position = mul(float4(I.position.xyz, 1.0f), m_viewport);
	position.xyz = position.xyz / position.w;

	result.col = I.color;
	result.pos = position;
	return result;
}
)CG";

const char* const kXboxPs = R"CG(struct vOut {
	float4 color : COLOR;
};

float4 main(vOut I) : COLOR
{
	return I.color;
}
)CG";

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
  if (builder == "ps2sdk") return "ps2sdk and gsKit";
  if (builder == "kallistios") return "KallistiOS";
  if (builder == "nxdk") return "nxdk";
  return shader_builder_name(builder);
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
  if (plat == "dreamcast") {
    return {"Makefile", kMakeDc, ". /root/work/tools/fg/kos/environ.sh\nmake -j8 2>&1 | tail -30\n", "game.elf", "game.elf", "/opt/toolchains/dc/sh-elf/bin/sh-elf-size"};
  }
  if (plat == "ps2") {
    return {"Makefile", kMakePs2, "export PS2DEV=/root/work/tools/fg/ps2dev PS2SDK=/root/work/tools/fg/ps2dev/ps2sdk GSKIT=/root/work/tools/fg/ps2dev/gsKit\nexport PATH=$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin:$PATH\nmake -j8 2>&1 | tail -30\n", "game.elf", "game.elf", "/root/work/tools/fg/ps2dev/ee/bin/mips64r5900el-ps2-elf-size"};
  }
  if (plat == "xbox") {
    return {"Makefile", kMakeXbox, "export NXDK_DIR=/root/work/tools/fg/nxdk PATH=/root/work/tools/fg/nxdk/bin:$PATH\nmake -j8 2>&1 | grep -E 'error|Error|undefined|XISO|XBE' | tail -30\n", "game.iso", "main.exe", "/usr/bin/size"};
  }
  return shader_recipe(plat);
}

std::vector<std::pair<std::string, std::string>> fixed_files(const std::string& plat) {
  if (plat == "3ds" || plat == "new3ds") return {{"vshader.v.pica", kVshader}};
  if (plat == "xbox") return {{"vs.vs.cg", kXboxVs}, {"ps.ps.cg", kXboxPs}};
  return shader_files(plat);
}

std::string fixed_defines(const std::string& plat) {
  // PLAT_LINES turns a frame's time into the scanlines the gate counts, for machines with no scanline counter to read.
  if (plat == "psp") return "#define PLAT_W 480\n#define PLAT_H 272\n#define PLAT_FOCAL 194\n#define PLAT_LINES 286\n";
  if (plat == "gamecube" || plat == "wii") return "#define PLAT_W 640\n#define PLAT_H 480\n#define PLAT_FOCAL 342\n#define PLAT_LINES 262\n";
  if (plat == "3ds" || plat == "new3ds") return "#define PLAT_W 400\n#define PLAT_H 240\n#define PLAT_FOCAL 171\n#define PLAT_LINES 240\n";
  if (plat == "dreamcast" || plat == "xbox") return "#define PLAT_W 640\n#define PLAT_H 480\n#define PLAT_FOCAL 342\n#define PLAT_LINES 262\n";
  if (plat == "ps2") return "#define PLAT_W 640\n#define PLAT_H 448\n#define PLAT_FOCAL 319\n#define PLAT_LINES 262\n";
  return shader_defines(plat);
}

std::string fixed_plat_source(const std::string& plat) {
  std::string shared = kFixedShared;
  if (plat == "psp") return shared + kPlatPsp;
  if (plat == "gamecube" || plat == "wii") return shared + kPlatCube;
  if (plat == "3ds" || plat == "new3ds") return (plat == "new3ds" ? std::string("#define PLAT_NEW 1\n") : std::string()) + shared + kPlat3ds;
  if (plat == "dreamcast") return shared + kFixedTurn + kPlatDc;
  if (plat == "ps2") return shared + kFixedTurn + kPlatPs2;
  if (plat == "xbox") return shared + kFixedTurn + kPlatXbox;
  return shader_plat_source(plat);
}

}  // namespace molten
