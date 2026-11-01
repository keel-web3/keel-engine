// packages/codec/src/byte-columns.ts, procedural-buffer.ts and rom-banks.ts.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <string>

#include "keel/retro.hpp"

namespace keel {
namespace {

std::size_t rows_of(ByteView bytes, int stride) {
  if (stride < 1 || stride > 4096 || bytes.size() > 8 * 1024 * 1024 || bytes.size() % static_cast<std::size_t>(stride)) throw std::range_error("Invalid byte-column buffer or stride");
  return bytes.size() / static_cast<std::size_t>(stride);
}

// Little-endian on every host, as DataView is told to read them.
std::uint32_t word_at(const std::uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }
void put_word(std::uint8_t* p, std::uint32_t w) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(w >> (8 * i));
}
float float_at(const std::uint8_t* p) { return std::bit_cast<float>(word_at(p)); }
void put_float(std::uint8_t* p, float v) { put_word(p, std::bit_cast<std::uint32_t>(v)); }

struct Run {
  int type;
  std::size_t start, count;
  Bytes steps;
};

}  // namespace

Bytes encode_byte_columns(ByteView bytes, int stride, bool is_signed) {
  const std::size_t rows = rows_of(bytes, stride), width = static_cast<std::size_t>(stride);
  Bytes out(bytes.size());
  for (std::size_t col = 0; col < width; ++col) {
    int previous = 0;
    for (std::size_t row = 0; row < rows; ++row) {
      const int value = bytes[row * width + col];
      const int delta = ((value - previous + 128) & 255) - 128;
      out[col * rows + row] = static_cast<std::uint8_t>(is_signed ? (delta * 2) ^ (delta >> 7) : delta);
      previous = value;
    }
  }
  return out;
}

Bytes decode_byte_columns(ByteView bytes, int stride, bool is_signed) {
  const std::size_t rows = rows_of(bytes, stride), width = static_cast<std::size_t>(stride);
  Bytes out(bytes.size());
  for (std::size_t col = 0; col < width; ++col) {
    int value = 0;
    for (std::size_t row = 0; row < rows; ++row) {
      const int delta = bytes[col * rows + row];
      value = (value + (is_signed ? (delta >> 1) ^ -(delta & 1) : delta)) & 255;
      out[row * width + col] = static_cast<std::uint8_t>(value);
    }
  }
  return out;
}

std::optional<Bytes> encode_float32_runs(ByteView source, int stride_in) {
  if (stride_in < 4 || stride_in > 4096 || stride_in % 4 || source.size() % static_cast<std::size_t>(stride_in)) throw std::invalid_argument("Invalid procedural stride");
  const auto stride = static_cast<std::size_t>(stride_in);
  const std::size_t rows = source.size() / stride;
  if (rows < 2 || rows > 262144) return std::nullopt;
  const std::uint8_t* src = source.data();
  Bytes steps(stride);
  const auto infer = [&](std::size_t start) -> std::optional<Run> {
    std::size_t count = 1;
    while (start + count < rows && std::memcmp(src + start * stride, src + (start + count) * stride, stride) == 0) ++count;
    if (count >= 2) return Run{1, start, count, {}};
    if (start + 4 > rows) return std::nullopt;
    for (std::size_t k = 0; k < stride; k += 4) {
      const float first = float_at(src + start * stride + k), second = float_at(src + (start + 1) * stride + k);
      const float step = static_cast<float>(static_cast<double>(second) - static_cast<double>(first));
      if (!std::isfinite(first) || !std::isfinite(step)) return std::nullopt;
      put_float(steps.data() + k, step);
    }
    count = 1;
    bool going = true;
    while (going && start + count < rows) {
      for (std::size_t k = 0; k < stride; k += 4) {
        const double first = float_at(src + start * stride + k), step = float_at(steps.data() + k);
        const float made = static_cast<float>(first + step * static_cast<double>(count));
        if (std::bit_cast<std::uint32_t>(made) != word_at(src + (start + count) * stride + k)) {
          going = false;
          break;
        }
      }
      if (going) ++count;
    }
    if (count >= 4) return Run{2, start, count, steps};
    return std::nullopt;
  };
  std::vector<Run> runs;
  std::size_t row = 0;
  std::optional<std::size_t> literal;
  bool inferred = false;
  while (row < rows) {
    if (auto run = infer(row)) {
      if (literal) runs.push_back({0, *literal, row - *literal, {}});
      literal.reset();
      row += run->count;
      runs.push_back(std::move(*run));
      inferred = true;
    } else {
      if (!literal) literal = row;
      ++row;
    }
  }
  if (literal) runs.push_back({0, *literal, rows - *literal, {}});
  if (!inferred) return std::nullopt;
  Bytes out;
  for (const Run& run : runs) {
    out.push_back(static_cast<std::uint8_t>(run.type));
    out.resize(out.size() + 4);
    put_word(out.data() + out.size() - 4, static_cast<std::uint32_t>(run.count));
    const std::size_t stored = run.type == 0 ? run.count * stride : stride;
    out.insert(out.end(), src + run.start * stride, src + run.start * stride + stored);
    if (run.type == 2) out.insert(out.end(), run.steps.begin(), run.steps.end());
  }
  return out;
}

Bytes decode_float32_runs(ByteView data, std::size_t length, int stride_in) {
  if (length > 536870912 || stride_in < 4 || stride_in > 4096 || stride_in % 4 || length % static_cast<std::size_t>(stride_in)) throw std::invalid_argument("Invalid procedural length or stride");
  const auto stride = static_cast<std::size_t>(stride_in);
  Bytes out(length);
  std::size_t cursor = 0, row = 0;
  const std::size_t rows = length / stride;
  while (cursor < data.size()) {
    if (cursor + 5 > data.size()) throw std::runtime_error("Truncated procedural run");
    const int type = data[cursor++];
    const std::size_t count = word_at(data.data() + cursor);
    cursor += 4;
    if (!count || count > rows - row || type > 2 || (type == 1 && count < 2) || (type == 2 && count < 4)) throw std::runtime_error("Invalid procedural run");
    const std::size_t stored = type == 0 ? count * stride : type == 1 ? stride : 2 * stride;
    if (cursor + stored > data.size()) throw std::runtime_error("Truncated procedural data");
    if (type == 0) {
      std::copy_n(data.data() + cursor, stored, out.data() + row * stride);
    } else if (type == 1) {
      for (std::size_t i = 0; i < count; ++i) std::copy_n(data.data() + cursor, stride, out.data() + (row + i) * stride);
    } else {
      for (std::size_t k = 0; k < stride; k += 4) {
        const double first = float_at(data.data() + cursor + k), step = float_at(data.data() + cursor + stride + k);
        if (!std::isfinite(first) || !std::isfinite(step)) throw std::runtime_error("Invalid affine seed or step");
        put_word(out.data() + row * stride + k, word_at(data.data() + cursor + k));
        for (std::size_t i = 1; i < count; ++i) put_float(out.data() + (row + i) * stride + k, static_cast<float>(first + step * static_cast<double>(i)));
      }
    }
    row += count;
    cursor += stored;
  }
  if (row != rows) throw std::runtime_error("Incomplete procedural rows");
  return out;
}

PackedBankRecords pack_bank_records(std::span<const Bytes> records, int bank_bytes) {
  if (bank_bytes < 1) throw std::runtime_error("invalid ROM bank size");
  const auto size = static_cast<std::size_t>(bank_bytes);
  std::vector<std::size_t> order(records.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  for (std::size_t id = 0; id < records.size(); ++id) {
    if (records[id].empty() || records[id].size() > size) throw std::runtime_error("record " + std::to_string(id) + " does not fit one ROM bank");
  }
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return records[a].size() > records[b].size(); });
  PackedBankRecords out;
  out.locations.resize(records.size());
  std::vector<std::size_t> used;
  for (const std::size_t id : order) {
    const Bytes& record = records[id];
    std::size_t bank = 0;
    while (bank < used.size() && used[bank] + record.size() > size) ++bank;
    if (bank == used.size()) {
      out.banks.emplace_back(size, std::uint8_t{0});
      used.push_back(0);
    }
    const std::size_t offset = used[bank];
    std::copy(record.begin(), record.end(), out.banks[bank].begin() + static_cast<std::ptrdiff_t>(offset));
    used[bank] = offset + record.size();
    out.locations[id] = {static_cast<int>(bank), static_cast<int>(offset)};
    out.payload_bytes += record.size();
  }
  out.padding_bytes = out.banks.size() * size - out.payload_bytes;
  return out;
}

}  // namespace keel
