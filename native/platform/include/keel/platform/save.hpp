// keel-save@1: one save format for every target. Plain fields with a name, a version and a digest, so a save from Steam
// opens on a phone. docs/SAVES.md has the bytes. SaveSlots holds the two-slot write.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "keel/platform/platform.hpp"

namespace keel::platform {

enum class FieldType : std::uint8_t { integer = 0, boolean = 1, bytes = 2, text = 3 };

struct SaveField {
  std::string name;
  FieldType type = FieldType::integer;
  std::int64_t integer = 0;              // integer and boolean
  std::vector<std::uint8_t> bytes;       // bytes and text
};

struct Save {
  std::string name;
  std::uint32_t version = 0;  // The game's save version: old saves move forward by it.
  std::uint32_t sequence = 0; // Which write this was. The higher good slot wins.
  std::vector<SaveField> fields;

  const SaveField* find(std::string_view field) const;
  void set_integer(std::string name, std::int64_t value);
  void set_boolean(std::string name, bool value);
  void set_bytes(std::string name, std::vector<std::uint8_t> value);
  void set_text(std::string name, std::string_view value);
  /** A small target keeps a marked subset: this drops every field not named. */
  void keep_only(const std::vector<std::string>& names);
};

/** Fields in the order given, so one save is one set of bytes. Names of 1 to 255 bytes, values under 64 KB. Empty if it can't be. */
std::vector<std::uint8_t> encode_save(const Save& save);
/** Nothing if the bytes are short, torn, or fail their digest. */
std::optional<Save> decode_save(const std::vector<std::uint8_t>& bytes);
/** CRC-32 (IEEE). A save's digest guards against damage, not an attacker, and has to run on a Z80. */
std::uint32_t save_digest(const std::uint8_t* data, std::size_t size);

struct LoadResult {
  std::optional<Save> save;
  bool fell_back = false;  // The newest slot was bad and an older one answered.
};

/** One save's two slots in a store, `name.0` and `name.1`. Write goes to the slot not holding the newest good save, and is
    read back. So a crash or a pulled battery mid-write leaves the last good save in the other slot. */
class SaveSlots {
 public:
  SaveSlots(SaveStore& store, std::string name);
  /** Sets the sequence itself. False if the write didn't read back whole; the last good save still stands. */
  bool write(Save save);
  LoadResult load();

 private:
  SaveStore& store_;
  std::string name_;
};

}  // namespace keel::platform
