// Plain bytes for generated results: a result saved here reloads with the same bits and holds no pointers. Little-endian as the
// hosts are; every array is a count, then its bytes. Sprint 4's cache stores these, and adds its own key and digest around them.
#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace keel {

class PlainWriter {
 public:
  template <class T>
  void value(const T& v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    bytes_.insert(bytes_.end(), p, p + sizeof(T));
  }
  template <class T>
  void array(const std::vector<T>& a) {
    value(static_cast<std::uint64_t>(a.size()));
    const auto* p = reinterpret_cast<const std::uint8_t*>(a.data());
    bytes_.insert(bytes_.end(), p, p + a.size() * sizeof(T));
  }
  void text(std::string_view s) {
    value(static_cast<std::uint64_t>(s.size()));
    bytes_.insert(bytes_.end(), s.begin(), s.end());
  }
  std::vector<std::uint8_t> take() { return std::move(bytes_); }

 private:
  std::vector<std::uint8_t> bytes_;
};

/** Reads what a PlainWriter wrote, in the same order. Throws std::runtime_error on short input. */
class PlainReader {
 public:
  explicit PlainReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  template <class T>
  T value() {
    T v;
    std::memcpy(&v, take(sizeof(T)), sizeof(T));
    return v;
  }
  template <class T>
  std::vector<T> array() {
    const auto n = static_cast<std::size_t>(value<std::uint64_t>());
    if (n > bytes_.size() / sizeof(T)) throw std::runtime_error("plain bytes end early");
    std::vector<T> a(n);
    if (n) std::memcpy(a.data(), take(n * sizeof(T)), n * sizeof(T));
    return a;
  }
  std::string text() {
    const auto n = static_cast<std::size_t>(value<std::uint64_t>());
    const auto* p = reinterpret_cast<const char*>(take(n));
    return std::string(p, n);
  }

 private:
  const std::uint8_t* take(std::size_t n) {
    if (at_ + n > bytes_.size()) throw std::runtime_error("plain bytes end early");
    const std::uint8_t* p = bytes_.data() + at_;
    at_ += n;
    return p;
  }
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
};

}  // namespace keel
