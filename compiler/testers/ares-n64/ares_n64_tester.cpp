// A headless N64 on ares v148's own core, with no window and no Nintendo firmware. A cartridge's first code normally
// comes from the PIF's boot ROM. Here a few self-written instructions stand in for it: they copy the cartridge's boot
// code to the RSP's memory and jump to it, which is all libdragon's open IPL3 asks of what ran before it.
// paraLLEl-RDP draws on the host's Vulkan, so lavapipe is enough. The replay's report sits in RDRAM, starting with MOLT.
// Usage: ares_n64_tester ROM OUT_BASE FRAMES   (frames of replay). Writes OUT_BASE.sav and OUT_BASE.ppm.
#include <n64/n64.hpp>

using namespace nall;

namespace {

std::vector<u8> slurp(const char* path) {
  std::vector<u8> out;
  FILE* f = fopen(path, "rb");
  if(!f) return out;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  out.resize(size);
  if(fread(out.data(), 1, size, f) != size_t(size)) out.clear();
  fclose(f);
  return out;
}

// t0 = 0xA4000040, t1 = 0xB0000040, t2 = 0xFC0. Copy words, set what IPL3 reads, jump.
const u32 boot[] = {
  0x3C08A400, 0x35080040, // lui t0,0xA400 ; ori t0,t0,0x40
  0x3C09B000, 0x35290040, // lui t1,0xB000 ; ori t1,t1,0x40
  0x240A0FC0,             // li t2,0xFC0
  0x8D2B0000,             // loop: lw t3,0(t1)
  0xAD0B0000,             // sw t3,0(t0)
  0x25080004,             // addiu t0,t0,4
  0x25290004,             // addiu t1,t1,4
  0x254AFFFC,             // addiu t2,t2,-4
  0x1540FFFA,             // bnez t2,loop
  0x00000000,             // nop
  0x24130000,             // li s3,0     (a cartridge)
  0x24140001,             // li s4,1     (NTSC)
  0x24150000,             // li s5,0     (cold reset)
  0x2416003F,             // li s6,0x3F  (the 6102 seed)
  0x24170000,             // li s7,0
  0x3C1DA400, 0x37BD1FF0, // lui sp,0xA400 ; ori sp,sp,0x1FF0
  0x3C08A400, 0x35080040, // lui t0,0xA400 ; ori t0,t0,0x40
  0x01000008,             // jr t0
  0x00000000,             // nop
};

struct Host : ares::Platform {
  std::shared_ptr<vfs::directory> system_pak = std::make_shared<vfs::directory>();
  std::shared_ptr<vfs::directory> game_pak;
  std::string out;
  u32 frames = 0;
  std::vector<u32> last;
  u32 last_w = 0, last_h = 0;

  auto pak(ares::Node::Object node) -> std::shared_ptr<vfs::directory> override {
    string name = node->name();
    if(name.endsWith("Cartridge")) return game_pak;
    return system_pak;
  }
  auto status(string_view message) -> void override {}

  auto video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void override {
    frames += 1;
    last_w = width;
    last_h = height;
    last.resize(width * height);
    for(u32 y = 0; y < height; y += 1) memcpy(last.data() + y * width, data + y * (pitch / 4), width * 4);
  }

  void picture() {
    FILE* f = fopen((out + ".ppm").c_str(), "wb");
    if(!f) return;
    fprintf(f, "P6\n%u %u\n255\n", last_w, last_h);
    for(u32 i = 0; i < last_w * last_h; i += 1) {
      u8 rgb[3] = {u8(last[i] >> 16), u8(last[i] >> 8), u8(last[i])};
      fwrite(rgb, 1, 3, f);
    }
    fclose(f);
  }
};

u8 ram_byte(u32 at) {
  return u8(ares::Nintendo64::rdram.ram.ares::Nintendo64::Memory::Writable::read<ares::Nintendo64::Byte>(at));
}

// Finds the report: MOLT, then the replay's frame count, low byte first.
s64 find_report(u32 frames) {
  for(u32 at = 0x1000; at + 32 < 0x400000; at += 32) {
    if(ram_byte(at) != 'M' || ram_byte(at + 1) != 'O' || ram_byte(at + 2) != 'L' || ram_byte(at + 3) != 'T') continue;
    if(ram_byte(at + 4) == u8(frames) && ram_byte(at + 5) == u8(frames >> 8)) return at;
  }
  return -1;
}

}  // namespace

int main(int argc, char** argv) {
  if(argc != 4) {
    fprintf(stderr, "usage: ares_n64_tester ROM OUT_BASE FRAMES\n");
    exit(2);
  }
  Host host;
  host.out = argv[2];
  u32 want = u32(atoi(argv[3]));
  ares::platform = &host;
  std::vector<u8> rom = slurp(argv[1]);
  if(rom.empty()) {
    fprintf(stderr, "no ROM at %s\n", argv[1]);
    exit(2);
  }
  std::vector<u8> pif(0x7c0, 0);
  for(size_t i = 0; i < sizeof(boot) / 4; i += 1) {
    for(int b = 0; b < 4; b += 1) pif[i * 4 + b] = u8(boot[i] >> (24 - b * 8));
  }
  host.system_pak->append("pif.ntsc.rom", {pif.data(), pif.size()});
  auto pak = std::make_shared<vfs::directory>();
  pak->setAttribute("title", "molten");
  pak->setAttribute("region", "NTSC");
  pak->setAttribute("cic", "CIC-NUS-6102");
  pak->setAttribute("id", "NMLE");
  pak->append("program.rom", {rom.data(), rom.size()});
  host.game_pak = pak;

  ares::Nintendo64::option("Enable GPU acceleration", "true");
  ares::Node::System root;
  if(!ares::Nintendo64::load(root, "[Nintendo] Nintendo 64 (NTSC)")) {
    fprintf(stderr, "ares wouldn't load an N64\n");
    exit(3);
  }
  if(auto port = root->find<ares::Node::Port>("Cartridge Slot")) {
    port->allocate();
    port->connect();
  }
  if(auto port = root->find<ares::Node::Port>("Controller Port 1")) {
    port->allocate("Gamepad");
    port->connect();
  }
  root->power(false);
  // Replays run at one tick a field, and a slow one takes more. Long enough, then it says so.
  u32 cap = want * 5 + 1200;
  s64 found = -1;
  while(host.frames < cap) {
    root->run();
    if(host.frames % 30 != 0 || host.frames == 0) continue;
    found = find_report(want);
    if(found >= 0) break;
  }
  if(found < 0) {
    fprintf(stderr, "no report after %u frames\n", host.frames);
    FILE* f = fopen((host.out + ".sav").c_str(), "wb");
    if(f) fclose(f);
    host.picture();
    _exit(1);
  }
  u32 until = host.frames + 4;
  while(host.frames < until) root->run();
  host.picture();
  FILE* f = fopen((host.out + ".sav").c_str(), "wb");
  for(u32 i = 0; f && i < 0x80000 && found + i < 0x400000; i += 1) fputc(ram_byte(u32(found + i)), f);
  if(f) fclose(f);
  printf("%u frames shown\n", host.frames);
  fflush(stdout);
  // ares's Vulkan teardown isn't made for a program that just stops, and the files are written.
  _exit(0);
}
