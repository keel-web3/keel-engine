// A headless ares: the emulator's own cores, with no window, no pad and no BIOS. It plays a ROM for N frames, then
// writes the cartridge's battery RAM and the last picture, as sameboy_tester does for the Game Boy.
// Usage: ares_tester SYSTEM ROM OUT_BASE FRAMES   (SYSTEM: nes, sms, gg). Writes OUT_BASE.sav and OUT_BASE.ppm.
#include <fc/fc.hpp>
#include <ms/ms.hpp>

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
    fprintf(stderr, "usage: ares_tester nes|sms|gg ROM OUT_BASE FRAMES\n");
    exit(2);
  }
  string system = argv[1];
  string rom_path = argv[2];
  Host host;
  host.out = argv[3];
  host.want = u32(atoi(argv[4]));
  ares::platform = &host;

  std::vector<u8> rom = slurp(rom_path.data());
  if(rom.empty()) {
    fprintf(stderr, "no ROM at %s\n", rom_path.data());
    exit(2);
  }
  std::vector<u8> ram(32 * 1024, 0);
  auto pak = std::make_shared<vfs::directory>();
  pak->setAttribute("title", "molten");
  pak->setAttribute("region", "NTSC-U");

  ares::Node::System root;
  if(system == "nes") {
    // The iNES header says the board. Molten's NES ROMs are MMC1 with 32 KB of battery RAM, as HVC-SXROM carts were.
    if(rom.size() < 16 || rom[0] != 'N') {
      fprintf(stderr, "not an iNES file\n");
      exit(2);
    }
    u32 prg = rom[4] * 16384;
    pak->setAttribute("board", "HVC-SXROM");
    pak->setAttribute("chip", "MMC1B2");
    pak->setAttribute("mirror", "");
    pak->append("program.rom", {rom.data() + 16, prg});
    std::vector<u8> chr(8192, 0);
    pak->append("character.ram", {chr.data(), chr.size()});
    pak->append("save.ram", {ram.data(), ram.size()});
    host.game_pak = pak;
    if(!ares::Famicom::load(root, "[Nintendo] Famicom (NTSC-U)")) exit(3);
  } else {
    pak->setAttribute("board", "Sega");
    pak->setAttribute("ms", false);
    pak->append("program.rom", {rom.data(), rom.size()});
    pak->append("save.ram", {ram.data(), ram.size()});
    host.game_pak = pak;
    string name = system == "gg" ? "[Sega] Game Gear (NTSC-U)" : "[Sega] Master System (NTSC-U)";
    if(!ares::MasterSystem::load(root, name)) exit(3);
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
