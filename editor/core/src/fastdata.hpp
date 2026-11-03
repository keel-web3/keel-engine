// Ring and table files in .keel/local/, per the Fast data section of keel-editor@1. [private]
#pragma once
#include "json.hpp"
#include "platform.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

/** One writer. A reader copies slot `n % capacity`, then rechecks seq: the slot was good if n + capacity > seq,
    because the writer may already be filling the slot for index seq. */
class RingWriter {
public:
  RingWriter(const std::filesystem::path& file, uint64_t capacity, uint64_t stride);
  ~RingWriter();
  RingWriter(const RingWriter&) = delete;
  void push(const void* data, size_t n); // n is clipped to stride
  uint64_t seq() const;
  uint64_t capacity() const { return capacity_; }
  uint64_t stride() const { return stride_; }

private:
  plat::Mapping map_;
  uint64_t capacity_, stride_;
};

/** Columns in Arrow's memory layout, written once and swapped in whole. */
class TableWriter {
public:
  explicit TableWriter(int64_t rows) : rows_(rows) {}
  void addI32(const std::string& name, const std::vector<int32_t>& v);
  void addI64(const std::string& name, const std::vector<int64_t>& v);
  void addF32(const std::string& name, const std::vector<float>& v);
  void addF64(const std::string& name, const std::vector<double>& v);
  void addUtf8(const std::string& name, const std::vector<std::string>& v);
  void write(const std::filesystem::path& file) const;

private:
  struct Column { std::string name, type, values, chars; };
  void addFixed(const std::string& name, const char* type, const void* p, size_t bytes, size_t count);
  int64_t rows_;
  std::vector<Column> cols_;
};

/** The header line of a table file: { format, rows, columns }. Throws CoreError on a bad file. */
Json readTableHeader(const std::filesystem::path& file);
/** Rows as JSON objects, read back from the file with positioned reads. */
Json readTableRows(const std::filesystem::path& file, int64_t from, int64_t count);
