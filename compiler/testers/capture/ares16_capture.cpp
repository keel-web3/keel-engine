// Opt-in multi-frame capture on ares v148. Tick 0 is the first video callback.
#include <md/md.hpp>
#include <sfc/sfc.hpp>

using namespace nall;

namespace {

// The one board Molten's SNES ROMs need: LoROM with 32 KB of battery RAM.
const char kBoards[] = R"BML(
board: MOLTEN-LOROM
  memory type=ROM content=Program
    map address=00-7d,80-ff:8000-ffff mask=0x8000
    map address=40-6f,c0-ef:0000-7fff mask=0x8000
  memory type=RAM content=Save
    map address=70-7d,f0-ff:0000-7fff mask=0x8000
)BML";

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

  auto pak(ares::Node::Object node) -> std::shared_ptr<vfs::directory> override {
    string name = node->name();
    if(name.endsWith("Cartridge")) return game_pak;
    return system_pak;
  }

  auto video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void override {
    u32 tick = frames++;
    if(next >= want.size() || tick != want[next]) return;
    next++;
    FILE* f = fopen((out + "/frame-" + std::to_string(tick) + ".ppm").c_str(), "wb");
    if(!f) { failed = true; return; }
    fprintf(f, "P6\n%u %u\n255\n", width, height);
    for(u32 y = 0; y < height; y += 1) {
      const u32* row = data + y * (pitch / 4);
      for(u32 x = 0; x < width; x += 1) {
        u8 rgb[3] = {u8(row[x] >> 16), u8(row[x] >> 8), u8(row[x])};
        if(fwrite(rgb, 1, 3, f) != 3) failed = true;
      }
    }
    if(fclose(f)) failed = true;
  }
};

}  // namespace

int main(int argc, char** argv) {
  if(argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-ares16-capture@2"); return 0; }
  if(argc < 6) {
    fprintf(stderr, "usage: ares16_capture md|snes ROM DIR PADS|- FRAME...\n");
    exit(2);
  }
  string system = argv[1];
  Host host;
  host.out = argv[3];
  for(int i = 5; i < argc; i++) host.want.push_back(u32(strtoul(argv[i], nullptr, 10)));
  if(std::string(argv[4]) != "-") { host.pads = slurp(argv[4]); if(host.pads.empty()) return fprintf(stderr, "invalid pad tape\n"), 2; }
  ares::platform = &host;

  std::vector<u8> rom = slurp(argv[2]);
  if(rom.empty()) {
    fprintf(stderr, "no ROM at %s\n", argv[2]);
    exit(2);
  }
  auto pak = std::make_shared<vfs::directory>();
  pak->setAttribute("title", "molten");
  pak->append("program.rom", {rom.data(), rom.size()});
  std::vector<u8> ram(32 * 1024, 0);
  pak->append("save.ram", {ram.data(), ram.size()});
  host.game_pak = pak;

  ares::Node::System root;
  if(system == "md") {
    pak->setAttribute("region", "NTSC-U");
    pak->setAttribute("bootable", true);
    auto save = pak->read("save.ram");
    save->setAttribute("mode", "lower");
    save->setAttribute("address", 0x200000);
    save->setAttribute("enable", false);
    if(!ares::MegaDrive::load(root, "[Sega] Mega Drive (NTSC-U)")) exit(3);
  } else if(system == "snes") {
    pak->setAttribute("region", "NTSC");
    pak->setAttribute("board", "MOLTEN-LOROM");
    host.system_pak->append("boards.bml", {(const u8*)kBoards, sizeof(kBoards) - 1});
    ares::SuperFamicom::option("Pixel Accuracy", "true");
    if(!ares::SuperFamicom::load(root, "[Nintendo] Super Famicom (NTSC)")) exit(3);
  } else { fprintf(stderr, "unknown system\n"); return 2; }
  if(auto port = root->find<ares::Node::Port>("Cartridge Slot")) {
    port->allocate();
    port->connect();
  }
  if(!host.pads.empty()) if(auto port = root->find<ares::Node::Port>("Controller Port 1")) {
    port->allocate(system == "md" ? "Fighting Pad" : "Gamepad"); port->connect();
  }
  root->power(false);
  while(host.next < host.want.size() && !host.failed) root->run();
  root->unload();
  return host.failed ? 2 : 0;
}
