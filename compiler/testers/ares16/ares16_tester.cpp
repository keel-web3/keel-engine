// A headless ares for the 16-bit machines: the emulator's own cores, with no window, no pad and no firmware. It plays a
// ROM for N frames, then writes the cartridge's battery RAM and the last picture, as ares_tester does for the 8-bit ones.
// The SNES's sound chip gets no IPL ROM, because that's firmware and Molten's ROMs make no sound yet.
// Usage: ares16_tester SYSTEM ROM OUT_BASE FRAMES   (SYSTEM: md, snes). Writes OUT_BASE.sav and OUT_BASE.ppm.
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
  u32 frames = 0, want = 0;

  auto pak(ares::Node::Object node) -> std::shared_ptr<vfs::directory> override {
    string name = node->name();
    if(name.endsWith("Cartridge")) return game_pak;
    return system_pak;
  }

  auto video(ares::Node::Video::Screen, const u32* data, u32 pitch, u32 width, u32 height) -> void override {
    frames += 1;
    if(frames != want) return;
    FILE* f = fopen((out + ".ppm").c_str(), "wb");
    if(!f) return;
    fprintf(f, "P6\n%u %u\n255\n", width, height);
    for(u32 y = 0; y < height; y += 1) {
      const u32* row = data + y * (pitch / 4);
      for(u32 x = 0; x < width; x += 1) {
        u8 rgb[3] = {u8(row[x] >> 16), u8(row[x] >> 8), u8(row[x])};
        fwrite(rgb, 1, 3, f);
      }
    }
    fclose(f);
  }
};

}  // namespace

int main(int argc, char** argv) {
  if(argc != 5) {
    fprintf(stderr, "usage: ares16_tester md|snes ROM OUT_BASE FRAMES\n");
    exit(2);
  }
  string system = argv[1];
  Host host;
  host.out = argv[3];
  host.want = u32(atoi(argv[4]));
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
  } else {
    pak->setAttribute("region", "NTSC");
    pak->setAttribute("board", "MOLTEN-LOROM");
    host.system_pak->append("boards.bml", {(const u8*)kBoards, sizeof(kBoards) - 1});
    ares::SuperFamicom::option("Pixel Accuracy", "true");
    if(!ares::SuperFamicom::load(root, "[Nintendo] Super Famicom (NTSC)")) exit(3);
  }
  if(auto port = root->find<ares::Node::Port>("Cartridge Slot")) {
    port->allocate();
    port->connect();
  }
  root->power(false);
  while(host.frames < host.want) root->run();
  root->save();
  auto saved = pak->read("save.ram");
  FILE* f = fopen((host.out + ".sav").c_str(), "wb");
  if(saved && f) {
    saved->seek(0);
    for(u64 i = 0; i < saved->size(); i += 1) fputc(saved->read(), f);
  }
  if(f) fclose(f);
  root->unload();
  return 0;
}
