// Ring and table writers, and the table reader behind table.page. [private]
// Offsets in a table header are from the start of the file. Fixed columns have data_offset equal to offset.
#include "fastdata.hpp"
#include "engine.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>

static_assert(std::endian::native == std::endian::little, "keel-editor@1 files are little-endian");
static_assert(std::atomic<uint64_t>::is_always_lock_free && sizeof(std::atomic<uint64_t>) == 8);

static const size_t kAlign = 64, kRingHeader = 64;

RingWriter::RingWriter(const std::filesystem::path& file, uint64_t capacity, uint64_t stride) : capacity_(capacity), stride_(stride) {
  map_ = plat::mapFile(file, size_t(kRingHeader + capacity * stride));
  auto* h = static_cast<uint64_t*>(map_.data);
  memset(map_.data, 0, map_.size);
  h[1] = capacity;
  h[2] = stride;
}

RingWriter::~RingWriter() { plat::unmapFile(map_); }

uint64_t RingWriter::seq() const { return reinterpret_cast<std::atomic<uint64_t>*>(map_.data)->load(std::memory_order_acquire); }

void RingWriter::push(const void* data, size_t n) {
  auto* seq = reinterpret_cast<std::atomic<uint64_t>*>(map_.data);
  uint64_t s = seq->load(std::memory_order_relaxed);
  char* slot = static_cast<char*>(map_.data) + kRingHeader + (s % capacity_) * stride_;
  n = std::min(n, size_t(stride_));
  memcpy(slot, data, n);
  if (n < stride_) memset(slot + n, 0, size_t(stride_) - n);
  seq->store(s + 1, std::memory_order_release);
}

void TableWriter::addFixed(const std::string& name, const char* type, const void* p, size_t bytes, size_t count) {
  if (int64_t(count) != rows_) throw CoreError("bad_table", "column " + name + " has the wrong row count");
  cols_.push_back({name, type, std::string(static_cast<const char*>(p), bytes), {}});
}
void TableWriter::addI32(const std::string& n, const std::vector<int32_t>& v) { addFixed(n, "i32", v.data(), v.size() * 4, v.size()); }
void TableWriter::addI64(const std::string& n, const std::vector<int64_t>& v) { addFixed(n, "i64", v.data(), v.size() * 8, v.size()); }
void TableWriter::addF32(const std::string& n, const std::vector<float>& v) { addFixed(n, "f32", v.data(), v.size() * 4, v.size()); }
void TableWriter::addF64(const std::string& n, const std::vector<double>& v) { addFixed(n, "f64", v.data(), v.size() * 8, v.size()); }

void TableWriter::addUtf8(const std::string& name, const std::vector<std::string>& v) {
  if (int64_t(v.size()) != rows_) throw CoreError("bad_table", "column " + name + " has the wrong row count");
  Column c{name, "utf8", {}, {}};
  std::vector<int32_t> offs{0};
  for (auto& s : v) {
    if (c.chars.size() + s.size() > 0x7fffffff) throw CoreError("bad_table", "column " + name + " is over 2 GB");
    c.chars += s;
    offs.push_back(int32_t(c.chars.size()));
  }
  c.values.assign(reinterpret_cast<const char*>(offs.data()), offs.size() * 4);
  cols_.push_back(std::move(c));
}

static size_t roundUp(size_t n) { return (n + kAlign - 1) / kAlign * kAlign; }

void TableWriter::write(const std::filesystem::path& file) const {
  // The header's length depends on the offsets and the offsets on its length, so grow until they agree.
  size_t base = kAlign;
  std::string head;
  for (;;) {
    Json::Array columns;
    size_t pos = base;
    for (auto& c : cols_) {
      Json j;
      j["name"] = c.name;
      j["type"] = c.type;
      j["offset"] = int64_t(pos);
      pos = roundUp(pos + c.values.size());
      j["data_offset"] = c.type == "utf8" ? int64_t(pos) : j["offset"];
      if (c.type == "utf8") pos = roundUp(pos + c.chars.size());
      columns.push_back(std::move(j));
    }
    Json h;
    h["format"] = "keel-table@1";
    h["rows"] = rows_;
    h["columns"] = Json(std::move(columns));
    head = h.dump();
    if (head.size() + 1 <= base) break;
    base = roundUp(head.size() + 1);
  }
  head.resize(base - 1, ' ');
  head += '\n';
  std::string out = std::move(head);
  auto pad = [&] { out.resize(roundUp(out.size()), '\0'); };
  for (auto& c : cols_) {
    out += c.values;
    pad();
    if (c.type == "utf8") { out += c.chars; pad(); }
  }
  atomicWrite(file, out);
}

Json readTableHeader(const std::filesystem::path& file) {
  FILE* f = plat::openFile(file, "rb");
  if (!f) throw CoreError("no_table", "no table file");
  std::string head;
  char buf[4096];
  size_t n, nl = std::string::npos;
  while (nl == std::string::npos && (n = fread(buf, 1, sizeof buf, f)) > 0) {
    head.append(buf, n);
    nl = head.find('\n');
  }
  fclose(f);
  Json h;
  if (nl == std::string::npos || !Json::parse(std::string_view(head).substr(0, nl), h) || !h.find("rows") || !h.find("columns"))
    throw CoreError("bad_table", "bad table header");
  return h;
}

static bool readAt(FILE* f, int64_t pos, void* out, size_t n) {
#ifdef _WIN32
  if (_fseeki64(f, pos, SEEK_SET) != 0) return false;
#else
  if (fseeko(f, off_t(pos), SEEK_SET) != 0) return false;
#endif
  return fread(out, 1, n, f) == n;
}

Json readTableRows(const std::filesystem::path& file, int64_t from, int64_t count) {
  Json h = readTableHeader(file);
  int64_t rows = h.find("rows")->asInt();
  int64_t end = std::min(rows, from + count);
  FILE* f = plat::openFile(file, "rb");
  if (!f) throw CoreError("no_table", "no table file");
  Json::Array out;
  bool ok = true;
  for (int64_t r = from; r < end && ok; r++) {
    Json row = Json(Json::Object{});
    for (auto& c : h.find("columns")->asArray()) {
      const std::string& name = c.find("name")->asString(), &type = c.find("type")->asString();
      int64_t off = c.find("offset")->asInt();
      if (type == "i32") { int32_t v; ok &= readAt(f, off + r * 4, &v, 4); row[name] = int64_t(v); }
      else if (type == "i64") { int64_t v; ok &= readAt(f, off + r * 8, &v, 8); row[name] = v; }
      else if (type == "f32") { float v; ok &= readAt(f, off + r * 4, &v, 4); row[name] = double(v); }
      else if (type == "f64") { double v; ok &= readAt(f, off + r * 8, &v, 8); row[name] = v; }
      else if (type == "utf8") {
        int32_t o[2];
        ok &= readAt(f, off + r * 4, o, 8);
        std::string s(ok ? size_t(o[1] - o[0]) : 0, '\0');
        if (ok && !s.empty()) ok &= readAt(f, c.find("data_offset")->asInt() + o[0], s.data(), s.size());
        row[name] = std::move(s);
      } else ok = false;
    }
    out.push_back(std::move(row));
  }
  fclose(f);
  if (!ok) throw CoreError("bad_table", "table file is damaged");
  return Json(std::move(out));
}
