#include "keel/platform/save.hpp"

#include <algorithm>
#include <cstring>

namespace keel::platform {

namespace {

constexpr std::uint8_t kMagic[4] = {'K', 'S', 'V', '1'};

void put16(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(std::uint8_t(v));
  out.push_back(std::uint8_t(v >> 8));
}
void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  put16(out, v & 0xFFFF);
  put16(out, v >> 16);
}

struct Reader {
  const std::vector<std::uint8_t>& data;
  std::size_t at = 0;
  std::size_t end = 0;
  bool ok = true;
  std::uint32_t u8() {
    if (at >= end) {
      ok = false;
      return 0;
    }
    return data[at++];
  }
  std::uint32_t u16() {
    std::uint32_t low = u8();
    return low | (u8() << 8);
  }
  std::uint32_t u32() {
    std::uint32_t low = u16();
    return low | (u16() << 16);
  }
  std::string text(std::size_t size) {
    if (size > end - at) {
      ok = false;
      return {};
    }
    std::string out(reinterpret_cast<const char*>(data.data() + at), size);
    at += size;
    return out;
  }
};

}  // namespace

const SaveField* Save::find(std::string_view field) const {
  for (const SaveField& f : fields) {
    if (f.name == field) return &f;
  }
  return nullptr;
}

void Save::set_integer(std::string name_of, std::int64_t value) {
  SaveField f;
  f.name = std::move(name_of);
  f.integer = value;
  fields.push_back(std::move(f));
}
void Save::set_boolean(std::string name_of, bool value) {
  set_integer(std::move(name_of), value ? 1 : 0);
  fields.back().type = FieldType::boolean;
}
void Save::set_bytes(std::string name_of, std::vector<std::uint8_t> value) {
  SaveField f;
  f.name = std::move(name_of);
  f.type = FieldType::bytes;
  f.bytes = std::move(value);
  fields.push_back(std::move(f));
}
void Save::set_text(std::string name_of, std::string_view value) {
  set_bytes(std::move(name_of), std::vector<std::uint8_t>(value.begin(), value.end()));
  fields.back().type = FieldType::text;
}
void Save::keep_only(const std::vector<std::string>& names) {
  std::erase_if(fields, [&](const SaveField& f) { return std::find(names.begin(), names.end(), f.name) == names.end(); });
}

std::uint32_t save_digest(const std::uint8_t* data, std::size_t size) {
  std::uint32_t crc = 0xFFFFFFFFu;
  for (std::size_t i = 0; i < size; i += 1) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit += 1) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

std::vector<std::uint8_t> encode_save(const Save& save) {
  if (save.name.empty() || save.name.size() > 255 || save.fields.size() > 0xFFFF) return {};
  std::vector<std::uint8_t> out(kMagic, kMagic + 4);
  put32(out, 0);  // Whole length, set below.
  put32(out, save.sequence);
  put32(out, save.version);
  out.push_back(std::uint8_t(save.name.size()));
  out.insert(out.end(), save.name.begin(), save.name.end());
  put16(out, std::uint32_t(save.fields.size()));
  for (const SaveField& f : save.fields) {
    if (f.name.empty() || f.name.size() > 255 || f.bytes.size() > 0xFFFF) return {};
    out.push_back(std::uint8_t(f.name.size()));
    out.insert(out.end(), f.name.begin(), f.name.end());
    out.push_back(std::uint8_t(f.type));
    if (f.type == FieldType::integer || f.type == FieldType::boolean) {
      put16(out, 8);
      put32(out, std::uint32_t(std::uint64_t(f.integer)));
      put32(out, std::uint32_t(std::uint64_t(f.integer) >> 32));
    } else {
      put16(out, std::uint32_t(f.bytes.size()));
      out.insert(out.end(), f.bytes.begin(), f.bytes.end());
    }
  }
  std::uint32_t whole = std::uint32_t(out.size() + 4);
  for (int i = 0; i < 4; i += 1) out[std::size_t(4 + i)] = std::uint8_t(whole >> (8 * i));
  put32(out, save_digest(out.data(), out.size()));
  return out;
}

std::optional<Save> decode_save(const std::vector<std::uint8_t>& bytes) {
  if (bytes.size() < 24 || std::memcmp(bytes.data(), kMagic, 4) != 0) return std::nullopt;
  Reader r{bytes, 4, bytes.size()};
  std::uint32_t whole = r.u32();
  if (whole != bytes.size()) return std::nullopt;
  r.end = bytes.size() - 4;
  std::uint32_t digest = 0;
  for (int i = 0; i < 4; i += 1) digest |= std::uint32_t(bytes[r.end + std::size_t(i)]) << (8 * i);
  if (digest != save_digest(bytes.data(), r.end)) return std::nullopt;
  Save save;
  save.sequence = r.u32();
  save.version = r.u32();
  save.name = r.text(r.u8());
  std::uint32_t count = r.u16();
  for (std::uint32_t i = 0; i < count && r.ok; i += 1) {
    SaveField f;
    f.name = r.text(r.u8());
    std::uint32_t type = r.u8();
    if (type > 3) return std::nullopt;
    f.type = FieldType(type);
    std::uint32_t size = r.u16();
    if (type <= 1) {
      if (size != 8) return std::nullopt;
      std::uint64_t low = r.u32();
      f.integer = std::int64_t(low | (std::uint64_t(r.u32()) << 32));
    } else {
      std::string text = r.text(size);
      f.bytes.assign(text.begin(), text.end());
    }
    save.fields.push_back(std::move(f));
  }
  if (!r.ok || r.at != r.end) return std::nullopt;
  return save;
}

SaveSlots::SaveSlots(SaveStore& store, std::string name) : store_(store), name_(std::move(name)) {}

namespace {

std::optional<Save> read_slot(SaveStore& store, const std::string& name) {
  std::vector<std::uint8_t> bytes;
  if (!store.read(name, bytes)) return std::nullopt;
  return decode_save(bytes);
}

bool saw_slot(SaveStore& store, const std::string& name) {
  std::vector<std::uint8_t> bytes;
  return store.read(name, bytes) && !bytes.empty();
}

}  // namespace

LoadResult SaveSlots::load() {
  std::string names[2] = {name_ + ".0", name_ + ".1"};
  std::optional<Save> slots[2] = {read_slot(store_, names[0]), read_slot(store_, names[1])};
  LoadResult out;
  // A slot that holds something it can't read is the torn newest write.
  bool damaged = (!slots[0] && saw_slot(store_, names[0])) || (!slots[1] && saw_slot(store_, names[1]));
  if (slots[0] && slots[1]) out.save = slots[0]->sequence >= slots[1]->sequence ? slots[0] : slots[1];
  else if (slots[0]) out.save = slots[0];
  else if (slots[1]) out.save = slots[1];
  out.fell_back = damaged && out.save.has_value();
  return out;
}

bool SaveSlots::write(Save save) {
  std::string names[2] = {name_ + ".0", name_ + ".1"};
  std::optional<Save> slots[2] = {read_slot(store_, names[0]), read_slot(store_, names[1])};
  int spare = 0;
  std::uint32_t top = 0;
  if (slots[0] && slots[1]) {
    spare = slots[0]->sequence >= slots[1]->sequence ? 1 : 0;
    top = std::max(slots[0]->sequence, slots[1]->sequence);
  } else if (slots[0]) {
    spare = 1;
    top = slots[0]->sequence;
  } else if (slots[1]) {
    top = slots[1]->sequence;
  }
  save.sequence = top + 1;
  std::vector<std::uint8_t> bytes = encode_save(save);
  if (bytes.empty() || !store_.write(names[spare], bytes)) return false;
  std::vector<std::uint8_t> back;
  return store_.read(names[spare], back) && back == bytes;
}

}  // namespace keel::platform
