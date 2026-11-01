// Where first_run results rest. A store holds entries, and the engine alone decides whether to trust one: an entry carries the digest of
// its bytes, and a bad one is generated again. A store may be empty, blocked or full, and a failed put is not an error. It's a speed-up.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel::generate {

using Bytes = std::vector<std::uint8_t>;

class Store {
 public:
  virtual ~Store() = default;
  virtual std::optional<Bytes> get(std::string_view key) = 0;
  virtual bool put(std::string_view key, std::span<const std::uint8_t> entry) = 0;
};

/** "KGC1", the sha256 of the bytes, the bytes. */
Bytes seal_entry(std::span<const std::uint8_t> bytes);
/** The bytes, or nothing when the entry is short, unmarked or doesn't hash to what it says. */
std::optional<Bytes> open_entry(std::span<const std::uint8_t> entry);

/** A cache folder: <dir>/<first two of key>/<key>.kgc. A write lands whole or not at all. */
class FolderStore final : public Store {
 public:
  explicit FolderStore(std::filesystem::path dir);
  std::optional<Bytes> get(std::string_view key) override;
  bool put(std::string_view key, std::span<const std::uint8_t> entry) override;
  std::filesystem::path file_of(std::string_view key) const;

 private:
  std::filesystem::path dir_;
};

/** Held in memory. WebAssembly's loader fills one from browser storage before generating, and drains what's new back to it. */
class MemoryStore final : public Store {
 public:
  std::optional<Bytes> get(std::string_view key) override;
  bool put(std::string_view key, std::span<const std::uint8_t> entry) override;
  /** Sets an entry that came from outside, which isn't new. */
  void offer(std::string_view key, Bytes entry);
  /** Entries put since the last drain, oldest key first. */
  std::map<std::string, Bytes> drain();

 private:
  std::map<std::string, Bytes, std::less<>> held_, fresh_;
};

}  // namespace keel::generate
