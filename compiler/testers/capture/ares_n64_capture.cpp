// Opt-in multi-frame capture on ares v148 and its Vulkan N64 renderer.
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
  std::vector<u32> want;
  size_t next = 0;
  bool failed = false;
  std::vector<u8> pads;
  auto input(ares::Node::Input::Input node) -> void override {
    if(auto button = node->cast<ares::Node::Input::Button>()) {
      static const char* names[] = {"Up", "Down", "Left", "Right", "A", "B", "C", "X", "Y", "Z", "L", "R", "Select", "Start", "C-Up", "C-Down", "C-Left", "C-Right"};
      u32 mask = 0;
      size_t at = size_t(frames) * 4;
      if(at + 4 <= pads.size()) for(int i = 0; i < 4; i++) mask |= u32(pads[at + i]) << (8 * i);
      for(unsigned i = 0; i < sizeof(names)/sizeof(names[0]); i++) if(node->name() == names[i]) { button->setValue(mask & (1u << i)); return; }
      button->setValue(false);
    }
  }
  std::vector<u32> last;
  u32 last_w = 0, last_h = 0;

  auto pak(ares::Node::Object node) -> std::shared_ptr<vfs::directory> override {
    string name = node->name();
    if(name.endsWith("Cartridge")) return game_pak;
    return system_pak;
  }
  auto status(string_view message) -> void override {}

  auto video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void override {
    u32 tick = frames++;
    if(next >= want.size() || tick != want[next]) return;
    ++next;
    last_w = width;
    last_h = height;
    last.resize(width * height);
    for(u32 y = 0; y < height; y += 1) memcpy(last.data() + y * width, data + y * (pitch / 4), width * 4);
    picture(tick);
  }

  void picture(u32 tick) {
    FILE* f = fopen((out + "/frame-" + std::to_string(tick) + ".ppm").c_str(), "wb");
    if(!f) { failed = true; return; }
    fprintf(f, "P6\n%u %u\n255\n", last_w, last_h);
    for(u32 i = 0; i < last_w * last_h; i += 1) {
      u8 rgb[3] = {u8(last[i] >> 16), u8(last[i] >> 8), u8(last[i])};
      if(fwrite(rgb, 1, 3, f) != 3) failed = true;
    }
    if(fclose(f)) failed = true;
  }
};

}  // namespace

int main(int argc, char** argv) {
  if(argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-ares-n64-capture@2"); fflush(stdout); _exit(0); }
  if(argc < 5) {
    fprintf(stderr, "usage: ares_n64_capture ROM DIR PADS|- FRAME...\n");
    exit(2);
  }
  Host host;
  host.out = argv[2];
  for(int i = 4; i < argc; i++) host.want.push_back(u32(strtoul(argv[i], nullptr, 10)));
  if(std::string(argv[3]) != "-") { host.pads = slurp(argv[3]); if(host.pads.empty()) { fprintf(stderr, "invalid pad tape\n"); _exit(2); } }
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
  while(host.next < host.want.size() && !host.failed) root->run();
  fflush(stdout); fflush(stderr);
  // The existing tester exits directly because ares Vulkan teardown is not safe here.
  _exit(host.failed ? 1 : 0);
}
