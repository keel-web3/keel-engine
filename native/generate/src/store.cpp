#include "keel/generate/store.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

#include "keel/sha256.hpp"

namespace keel::generate {
namespace {
constexpr std::uint8_t kMark[4] = {'K', 'G', 'C', '1'};
}

Bytes seal_entry(std::span<const std::uint8_t> bytes) {
  Bytes out(4 + 32 + bytes.size());
  std::copy_n(kMark, 4, out.begin());
  const Digest d = sha256(bytes);
  std::copy(d.begin(), d.end(), out.begin() + 4);
  std::copy(bytes.begin(), bytes.end(), out.begin() + 36);
  return out;
}

std::optional<Bytes> open_entry(std::span<const std::uint8_t> entry) {
  if (entry.size() < 36 || !std::equal(kMark, kMark + 4, entry.begin())) return std::nullopt;
  const auto body = entry.subspan(36);
  const Digest d = sha256(body);
  if (!std::equal(d.begin(), d.end(), entry.begin() + 4)) return std::nullopt;
  return Bytes(body.begin(), body.end());
}

FolderStore::FolderStore(std::filesystem::path dir) : dir_(std::move(dir)) {}

std::filesystem::path FolderStore::file_of(std::string_view key) const {
  return dir_ / std::string(key.substr(0, 2)) / (std::string(key) + ".kgc");
}

std::optional<Bytes> FolderStore::get(std::string_view key) {
  std::ifstream in(file_of(key), std::ios::binary);
  if (!in) return std::nullopt;
  return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool FolderStore::put(std::string_view key, std::span<const std::uint8_t> entry) {
  std::error_code ec;
  const std::filesystem::path file = file_of(key);
  std::filesystem::create_directories(file.parent_path(), ec);
  if (ec) return false;
  std::filesystem::path scratch = file;
  scratch += ".tmp";
  {
    std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(entry.data()), static_cast<std::streamsize>(entry.size()));
    if (!out) return false;
  }
  std::filesystem::rename(scratch, file, ec);
  return !ec;
}

std::optional<Bytes> MemoryStore::get(std::string_view key) {
  const auto it = held_.find(key);
  if (it == held_.end()) return std::nullopt;
  return it->second;
}

bool MemoryStore::put(std::string_view key, std::span<const std::uint8_t> entry) {
  Bytes copy(entry.begin(), entry.end());
  held_.insert_or_assign(std::string(key), copy);
  fresh_.insert_or_assign(std::string(key), std::move(copy));
  return true;
}

void MemoryStore::offer(std::string_view key, Bytes entry) { held_.insert_or_assign(std::string(key), std::move(entry)); }

std::map<std::string, Bytes> MemoryStore::drain() {
  std::map<std::string, Bytes> out;
  for (auto& [key, entry] : fresh_) out.emplace(key, std::move(entry));
  fresh_.clear();
  return out;
}

}  // namespace keel::generate
