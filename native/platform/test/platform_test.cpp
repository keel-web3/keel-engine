// Saves and the platform registry. With KEEL_TARGET_PACKS set, the same program also holds the pack's backend and layer:
// keel_platform_test PACK_GFX PACK_PLATFORM.
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "keel/gpu/gfx.hpp"
#include "keel/platform/platform.hpp"
#include "keel/platform/save.hpp"

using namespace keel::platform;

namespace {

int failed = 0, passed = 0;
void check(const char* name, bool ok) {
  if (ok) passed += 1;
  else {
    failed += 1;
    std::printf("FAILED %s\n", name);
  }
}

class MemoryStore : public SaveStore {
 public:
  std::map<std::string, std::vector<std::uint8_t>> files;
  int tear_after = -1;  // The next write stops after this many bytes, as a pulled battery does.
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override {
    auto hit = files.find(name);
    if (hit == files.end()) return false;
    out = hit->second;
    return true;
  }
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override {
    if (tear_after >= 0) {
      files[name].assign(bytes.begin(), bytes.begin() + tear_after);
      tear_after = -1;
      return false;
    }
    files[name] = bytes;
    return true;
  }
  bool remove(const std::string& name) override { return files.erase(name) != 0; }
};

Save sample(std::int64_t credits) {
  Save s;
  s.name = "ledger";
  s.version = 3;
  s.set_integer("credits", credits);
  s.set_boolean("docked", true);
  s.set_text("pilot", "Ada");
  s.set_bytes("cargo", {1, 2, 3});
  return s;
}

std::string hex(const std::vector<std::uint8_t>& bytes) {
  std::string out;
  char b[3];
  for (std::uint8_t v : bytes) {
    std::snprintf(b, sizeof(b), "%02x", v);
    out += b;
  }
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  Save s = sample(-5);
  s.sequence = 7;
  auto bytes = encode_save(s);
  auto back = decode_save(bytes);
  check("save.round_trip", back && back->name == "ledger" && back->version == 3 && back->sequence == 7 && back->find("credits")->integer == -5 && back->find("docked")->integer == 1 && back->find("cargo")->bytes.size() == 3);
  check("save.same_bits", back && encode_save(*back) == bytes);
  // The golden bytes: packages/keel/test/save.test.ts holds the TypeScript reader to this same line.
  check("save.golden", hex(bytes) == "4b5356315a0000000700000003000000066c656467657204000763726564697473000800fbffffffffffffff06646f636b656401080001000000000000000570696c6f7403030041646105636172676f020300010203e91b8d1d");
  for (std::size_t i = 0; i < bytes.size(); i += 1) {
    auto bad = bytes;
    bad[i] ^= 0x10;
    if (decode_save(bad).has_value()) check("save.every_flipped_byte_refused", false);
  }
  check("save.every_flipped_byte_refused", true);
  auto cut = bytes;
  cut.resize(bytes.size() - 1);
  check("save.short_refused", !decode_save(cut));
  Save small = sample(1);
  small.keep_only({"credits"});
  check("save.keep_only", small.fields.size() == 1 && small.find("credits") != nullptr);
  Save wrong;
  check("save.needs_a_name", encode_save(wrong).empty());

  MemoryStore store;
  SaveSlots slots(store, "ledger");
  check("slots.empty", !slots.load().save.has_value());
  check("slots.first_write", slots.write(sample(100)));
  check("slots.first_read", slots.load().save->find("credits")->integer == 100 && slots.load().save->sequence == 1);
  check("slots.second_write", slots.write(sample(200)));
  check("slots.uses_both", store.files.count("ledger.0") == 1 && store.files.count("ledger.1") == 1);
  check("slots.newest_wins", slots.load().save->find("credits")->integer == 200 && !slots.load().fell_back);
  // A pull mid-write can only hit the spare slot, whatever byte it stops at.
  for (std::size_t at : {std::size_t(0), std::size_t(1), std::size_t(10), encode_save(sample(300)).size() - 1}) {
    store.tear_after = int(at);
    check("slots.torn_write_says_so", !slots.write(sample(300)));
    auto result = slots.load();
    check("slots.torn_write_keeps_the_last_good", result.save && result.save->find("credits")->integer == 200);
    if (at > 0) check("slots.torn_write_is_a_fall_back", result.fell_back);
  }
  check("slots.recovers", slots.write(sample(400)) && slots.load().save->find("credits")->integer == 400);
  // Damage after the fact: a bad digest falls back to the last good slot.
  std::string newest = store.files["ledger.0"].size() && decode_save(store.files["ledger.0"])->sequence > decode_save(store.files["ledger.1"])->sequence ? "ledger.0" : "ledger.1";
  store.files[newest][20] ^= 0xFF;
  auto fell = slots.load();
  check("slots.bad_digest_falls_back", fell.fell_back && fell.save && fell.save->find("credits")->integer == 200);
  check("slots.writes_over_the_bad_slot", slots.write(sample(500)) && slots.load().save->find("credits")->integer == 500);

  auto platform = make_platform("folder");
  check("platform.folder_is_there", platform != nullptr && platform->name() == "folder" && platform->users().signed_in().size() == 1 && !platform->online().available());
  check("platform.none_by_that_name", make_platform("nothing") == nullptr && make_gfx_backend("nothing") == nullptr);
  if (argc == 3) {
    auto gfx = make_gfx_backend(argv[1]);
    check("pack.gfx_backend_joined", gfx != nullptr && gfx->backend() == keel::gpu::Backend::pack);
    if (gfx) check("pack.gfx_backend_answers", !gfx->renderer().empty());
    auto packed = make_platform(argv[2]);
    check("pack.platform_joined", packed != nullptr && packed->name() == argv[2]);
    if (packed) {
      SaveSlots there(packed->saves(), "ledger");
      check("pack.saves_through_its_layer", there.write(sample(9)) && there.load().save->find("credits")->integer == 9);
      check("pack.has_every_part", packed->users().signed_in().size() == 1 && packed->controllers().count() == 1 && packed->achievements().unlock("first") && packed->achievements().unlocked("first") && packed->online().available());
    }
  }
  std::printf("%d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
}
