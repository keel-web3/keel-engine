// See and diff: a picture for a part or a value, so an agent can compare what it can't read. Same bytes every time.
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <array>
#include <cstring>
#include <functional>
#include <filesystem>
#include <fstream>
#include <set>

#include "check.hpp"
#include "json.hpp"
#include "tools.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgb;
  Image(int width, int height) : w(width), h(height), rgb(size_t(width) * size_t(height) * 3, 16) {}
  void put(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    size_t at = (size_t(y) * size_t(w) + size_t(x)) * 3;
    rgb[at] = r;
    rgb[at + 1] = g;
    rgb[at + 2] = b;
  }
  void line(int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    while (true) {
      put(x0, y0, r, g, b);
      if (x0 == x1 && y0 == y1) break;
      int e2 = err * 2;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }
};

uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc = 0xffffffffu) {
  for (size_t i = 0; i < size; i += 1) {
    crc ^= data[i];
    for (int k = 0; k < 8; k += 1) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
  }
  return crc;
}

void chunk(std::string& out, const char* type, const std::string& data) {
  uint32_t n = uint32_t(data.size());
  const uint8_t size[4] = {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)};
  out.append(reinterpret_cast<const char*>(size), 4);
  std::string body = std::string(type) + data;
  out += body;
  uint32_t c = ~crc32(reinterpret_cast<const uint8_t*>(body.data()), body.size());
  const uint8_t tail[4] = {uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
  out.append(reinterpret_cast<const char*>(tail), 4);
}

// A PNG with stored blocks. It's big and it's plain, with no compressor to carry.
std::string png_of(const Image& im) {
  std::string raw;
  for (int y = 0; y < im.h; y += 1) {
    raw += char(0);
    raw.append(reinterpret_cast<const char*>(im.rgb.data()) + size_t(y) * size_t(im.w) * 3, size_t(im.w) * 3);
  }
  std::string z = "\x78\x01";
  for (size_t at = 0; at < raw.size(); at += 65535) {
    size_t n = std::min<size_t>(65535, raw.size() - at);
    z += char(at + n == raw.size() ? 1 : 0);
    z += char(n & 255);
    z += char(n >> 8);
    z += char(~n & 255);
    z += char((~n >> 8) & 255);
    z.append(raw, at, n);
  }
  uint32_t a = 1, b = 0;
  for (unsigned char c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  uint32_t adler = (b << 16) | a;
  for (int s = 24; s >= 0; s -= 8) z += char((adler >> s) & 255);
  std::string out = "\x89PNG\r\n\x1a\n";
  std::string head;
  for (int v : {im.w, im.h}) {
    for (int s = 24; s >= 0; s -= 8) head += char((v >> s) & 255);
  }
  head += char(8);
  head += char(2);
  head.append(3, char(0));
  chunk(out, "IHDR", head);
  chunk(out, "IDAT", z);
  chunk(out, "IEND", "");
  return out;
}

std::string hex16(uint64_t v) {
  char text[32];
  std::snprintf(text, sizeof(text), "%016llx", (unsigned long long)v);
  return text;
}

uint64_t fnv_bytes(const std::vector<uint8_t>& data) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (uint8_t c : data) {
    h ^= c;
    h *= 0x100000001b3ull;
  }
  return h;
}

std::string write_png(const Image& im, const Args& a, const std::string& name) {
  std::error_code ec;
  std::string path = a.out;
  if (path.empty()) {
    fs::path dir = fs::temp_directory_path(ec) / "molten-see";
    fs::create_directories(dir, ec);
    path = (dir / (name + ".png")).string();
  }
  std::ofstream(path, std::ios::binary) << png_of(im);
  return path;
}

// Integer maths once vertices are read, so two machines draw the same pixels.
struct Mesh {
  std::vector<int64_t> v;  // x, y, z in 1/4096, then shade, part.
  size_t triangles = 0;
};

const int kStride = 8;

Image draw_mesh(const std::vector<float>& art, const std::string& view, int size, Mesh& info) {
  Image im(size, size);
  size_t count = art.size() / kStride;
  info.triangles = count / 3;
  if (count < 3) return im;
  // cos and sin in 1/4096.
  int yc = 2896, ys = 2896, pc = 3547, ps = 2048;
  if (view == "front") { yc = 4096; ys = 0; pc = 4096; ps = 0; }
  if (view == "side") { yc = 0; ys = 4096; pc = 4096; ps = 0; }
  if (view == "top") { yc = 4096; ys = 0; pc = 0; ps = 4096; }
  std::vector<std::array<int64_t, 3>> p(count);
  std::vector<int> shade(count);
  int64_t lo[3] = {INT64_MAX, INT64_MAX, INT64_MAX}, hi[3] = {INT64_MIN, INT64_MIN, INT64_MIN};
  auto turn = [&](int64_t x, int64_t y, int64_t z, int64_t out[3]) {
    int64_t x1 = (x * yc + z * ys) / 4096, z1 = (z * yc - x * ys) / 4096;
    out[0] = x1;
    out[1] = (y * pc - z1 * ps) / 4096;
    out[2] = (y * ps + z1 * pc) / 4096;
  };
  for (size_t i = 0; i < count; i += 1) {
    const float* f = art.data() + i * kStride;
    int64_t t[3], n[3];
    turn(int64_t(f[0] * 4096.0f), int64_t(f[1] * 4096.0f), int64_t(f[2] * 4096.0f), t);
    turn(int64_t(f[3] * 4096.0f), int64_t(f[4] * 4096.0f), int64_t(f[5] * 4096.0f), n);
    for (int k = 0; k < 3; k += 1) {
      p[i][size_t(k)] = t[k];
      lo[k] = std::min(lo[k], t[k]);
      hi[k] = std::max(hi[k], t[k]);
    }
    shade[i] = int(std::clamp<int64_t>((n[2] * 3 + n[1] * 2) / 5, 0, 4096));
  }
  int64_t span = std::max<int64_t>(std::max(hi[0] - lo[0], hi[1] - lo[1]), 1);
  int64_t scale = (int64_t(size) - 8) * 65536 / span;
  int64_t mx = (lo[0] + hi[0]) / 2, my = (lo[1] + hi[1]) / 2;
  std::vector<int64_t> depth(size_t(size) * size_t(size), INT64_MIN);
  for (size_t i = 0; i + 2 < count; i += 3) {
    int64_t sx[3], sy[3];
    for (int k = 0; k < 3; k += 1) {
      sx[k] = (p[i + size_t(k)][0] - mx) * scale / 65536 + size / 2;
      sy[k] = size / 2 - (p[i + size_t(k)][1] - my) * scale / 65536;
    }
    int64_t area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0) continue;
    int x0 = int(std::max<int64_t>(*std::min_element(sx, sx + 3), 0)), x1 = int(std::min<int64_t>(*std::max_element(sx, sx + 3), size - 1));
    int y0 = int(std::max<int64_t>(*std::min_element(sy, sy + 3), 0)), y1 = int(std::min<int64_t>(*std::max_element(sy, sy + 3), size - 1));
    const float* f = art.data() + i * kStride;
    uint32_t part = uint32_t(f[6]);
    uint32_t hue = part * 2654435761u;
    int base[3] = {90 + int((hue >> 24) & 127), 90 + int((hue >> 16) & 127), 90 + int((hue >> 8) & 127)};
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        int64_t a0 = (sx[2] - sx[1]) * (y - sy[1]) - (sy[2] - sy[1]) * (x - sx[1]);
        int64_t a1 = (sx[0] - sx[2]) * (y - sy[2]) - (sy[0] - sy[2]) * (x - sx[2]);
        int64_t a2 = (sx[1] - sx[0]) * (y - sy[0]) - (sy[1] - sy[0]) * (x - sx[0]);
        bool in = area > 0 ? (a0 >= 0 && a1 >= 0 && a2 >= 0) : (a0 <= 0 && a1 <= 0 && a2 <= 0);
        if (!in) continue;
        int64_t z = (a0 * p[i][2] + a1 * p[i + 1][2] + a2 * p[i + 2][2]) / area;
        size_t at = size_t(y) * size_t(size) + size_t(x);
        if (z < depth[at]) continue;
        depth[at] = z;
        int s = (a0 * shade[i] + a1 * shade[i + 1] + a2 * shade[i + 2]) / area;
        int light = 1024 + s * 3 / 4;
        im.put(x, y, uint8_t(std::min(255, base[0] * light / 4096)), uint8_t(std::min(255, base[1] * light / 4096)), uint8_t(std::min(255, base[2] * light / 4096)));
      }
    }
  }
  return im;
}

struct RecipePath {
  std::string name, part;
  std::vector<std::pair<std::string, std::string>> args;
};

RecipePath read_recipe_path(const std::string& path, const std::vector<std::pair<std::string, std::string>>& named) {
  RecipePath out;
  size_t open = path.find('(');
  size_t end = open;
  std::string rest;
  if (open != std::string::npos) {
    out.name = path.substr(0, open);
    end = path.find(')', open);
    std::string inside = path.substr(open + 1, end - open - 1);
    size_t at = 0;
    while (at < inside.size()) {
      size_t comma = inside.find(',', at);
      std::string one = inside.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
      size_t colon = one.find(':');
      if (colon != std::string::npos) {
        std::string key = one.substr(0, colon), value = one.substr(colon + 1);
        key.erase(0, key.find_first_not_of(' '));
        value.erase(0, value.find_first_not_of(' '));
        out.args.emplace_back(key, value);
      }
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
    rest = end == std::string::npos || end + 1 >= path.size() ? "" : path.substr(end + 2);
  } else {
    size_t dot = path.find('.');
    out.name = path.substr(0, dot);
    rest = dot == std::string::npos ? "" : path.substr(dot + 1);
  }
  if (rest.size() >= 4 && rest.compare(rest.size() - 4, 4, ".art") == 0) rest.resize(rest.size() - 4);
  if (rest == "art") rest.clear();
  out.part = rest;
  out.args.insert(out.args.end(), named.begin(), named.end());
  return out;
}

bool part_matches(const std::string& path, const std::string& want) {
  if (want.empty()) return true;
  if (path == want) return true;
  return path.rfind(want + ".", 0) == 0 || path.rfind(want + "[", 0) == 0;
}

struct RecipeRun {
  JsonValue parts;  // One JSON object per part, those the path asked for.
  std::vector<float> art;
  std::vector<double> colours;  // hull, trim and glow, when the recipe's identity holds them.
};

// A recipe program's output into the parts a path asked for.
bool read_rows(const std::string& output, const std::string& data, const RecipePath& path, RecipeRun& out, std::string* names = nullptr) {
  JsonValue all;
  if (!parse_json(output, all)) return false;
  out.parts.kind = JsonValue::Arr;
  size_t at = 0;
  if (const JsonValue* colours = all.find("colours")) {
    for (const JsonValue& c : colours->items) out.colours.push_back(c.number());
  }
  const JsonValue* rows = all.find("parts");
  for (size_t i = 0; rows != nullptr && i < rows->items.size(); i += 1) {
    if (at + 4 > data.size()) return false;
    uint32_t n = 0;
    std::memcpy(&n, data.data() + at, 4);
    at += 4;
    if (part_matches(rows->items[i].str("path"), path.part)) {
      out.parts.items.push_back(rows->items[i]);
      size_t from = out.art.size();
      out.art.resize(from + n);
      std::memcpy(out.art.data() + from, data.data() + at, size_t(n) * 4);
    }
    at += size_t(n) * 4;
  }
  if (out.parts.items.empty() && names != nullptr) {
    for (size_t i = 0; rows != nullptr && i < rows->items.size() && i < 24; i += 1) *names += (i > 0 ? ", " : "") + rows->items[i].str("path");
  }
  return true;
}

int recipe_rows(const std::string& where, const RecipePath& path, const Args& a, RecipeRun& out) {
  Project project;
  Diagnostics diags;
  if (load_project({where}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Module* home = nullptr;
  Decl* recipe = find_recipe(project, path.name, home);
  if (recipe == nullptr) return tool_error(Code::MOL0605, where, "no recipe is named `" + path.name + "`", a.json);
  std::error_code ec;
  fs::path file = fs::temp_directory_path(ec) / ("molten-art-" + std::to_string(::getpid()) + ".bin");
  std::string output;
  int code = recipe_program(project, *home, *recipe, path.args, path.name, where, a.json, file.string(), output);
  if (code != 0) return code;
  std::string data = read_file(file.string());
  fs::remove(file, ec);
  std::string names;
  read_rows(output, data, path, out, &names);
  if (out.parts.items.empty()) {
    return tool_error(Code::MOL0605, where, "`" + path.part + "` isn't a part of " + path.name + ": it has " + names, a.json);
  }
  return 0;
}

int see_recipe(const Args& a) {
  std::string where = project_path(a.plain, 1);
  RecipePath path = read_recipe_path(a.plain[0], a.named);
  std::string view = a.opt("view", "iso");
  RecipeRun run;
  int code = recipe_rows(where, path, a, run);
  if (code != 0) return code;
  Mesh info;
  Image im = draw_mesh(run.art, view, 320, info);
  uint64_t pixels = fnv_bytes(im.rgb);
  std::string image = write_png(im, a, path.name + "-" + hex16(pixels));
  size_t lit = 0;
  for (size_t i = 0; i < im.rgb.size(); i += 3) lit += im.rgb[i] != 16 || im.rgb[i + 1] != 16 || im.rgb[i + 2] != 16;
  JsonValue out;
  out.set("path") = json_text(a.plain[0]);
  out.set("image") = json_text(image);
  out.set("pixels") = json_text(hex16(pixels));
  out.set("view") = json_text(view);
  out.set("parts") = json_number(static_cast<long long>(run.parts.items.size()));
  out.set("triangles") = json_number(static_cast<long long>(info.triangles));
  out.set("coverage") = json_number(static_cast<long long>(lit * 100 / (size_t(im.w) * size_t(im.h))));
  // Its size in the model's own units, so a report of "too short" can be read off.
  JsonValue& box = out.set("bounds");
  std::string text_box;
  const char* axis[3] = {"x", "y", "z"};
  for (size_t k = 0; k < 3; k += 1) {
    float lo = 1e30f, hi = -1e30f;
    for (size_t i = k; i < run.art.size(); i += kStride) {
      lo = std::min(lo, run.art[i]);
      hi = std::max(hi, run.art[i]);
    }
    char number[96];
    std::snprintf(number, sizeof(number), "[%.6g,%.6g]", double(lo), double(hi));
    JsonValue range;
    parse_json(number, range);
    box.set(axis[k]) = range;
    std::snprintf(number, sizeof(number), " %s %.6g..%.6g (%.6g)", axis[k], double(lo), double(hi), double(hi - lo));
    text_box += number;
  }
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s: %zu parts, %zu triangles, pixels %s\nbounds%s\n%s\n", a.plain[0].c_str(), run.parts.items.size(), info.triangles, hex16(pixels).c_str(), text_box.c_str(), image.c_str());
  return 0;
}

double as_number(const JsonValue& v, bool& ok) {
  if (v.kind == JsonValue::Bool) return v.yes ? 1 : 0;
  if (v.kind == JsonValue::Num) return v.number();
  if (v.kind == JsonValue::Str && v.text == "inf") return 1e308;
  ok = false;
  return 0;
}

int see_run(const Args& a) {
  std::string file = a.opt("replay");
  bool ok = false;
  JsonValue replay;
  std::string text = read_file(file, &ok);
  if (!ok || !parse_json(text, replay)) return tool_error(Code::MOL0614, file, "can't read " + file, a.json);
  std::string path = a.plain[0];
  Slice slice;
  int code = build_slice(replay_entry(file, replay), a.json, slice);
  if (code != -1) return code;
  long long frames = replay.num("frames");
  bool table = path.find('.') == std::string::npos && path.find('[') == std::string::npos;
  if (table) {
    // A table as a map: each row at its first vector, seen from above.
    long long frame = std::strtoll(a.opt("frame", std::to_string(frames)).c_str(), nullptr, 10);
    Ran ran;
    if (!play(slice, file, {frame}, ran) || ran.snapshots.empty()) return tool_error(Code::MOL0614, file, "this run has no frame " + std::to_string(frame), a.json);
    JsonValue got;
    std::string error;
    if (!lookup(ran.snapshots[0], path, got, error)) return tool_error(Code::MOL0605, file, error, a.json);
    std::vector<std::array<double, 2>> dots;
    // What a row was given isn't where it is, so `in` fields don't count.
    std::set<std::string> inputs;
    {
      Project project;
      Diagnostics diags;
      if (load_project({replay_entry(file, replay)}, project, diags)) check_project(project, diags);
      Found found;
      if (find_path(project, path, found)) {
        for (const DeclP& m : found.decl->members) {
          if (m->kind == DK::In) inputs.insert(m->name);
        }
      }
    }
    std::string field = a.opt("field");
    std::function<const JsonValue*(const JsonValue&, std::string&, std::string)> first_vec = [&](const JsonValue& v, std::string& name, std::string prefix) -> const JsonValue* {
      if (v.kind == JsonValue::Arr && v.items.size() == 3 && v.items[0].kind == JsonValue::Num) { name = prefix; return &v; }
      for (const auto& f : v.fields) {
        if (prefix.empty() && inputs.count(f.first) != 0) continue;
        if (const JsonValue* hit = first_vec(f.second, name, prefix.empty() ? f.first : prefix + "." + f.first)) return hit;
      }
      return nullptr;
    };
    std::string used;
    const JsonValue* columns = got.find("columns");
    long long count = got.num("count");
    for (long long r = 0; columns != nullptr && r < count; r += 1) {
      JsonValue row;
      row.kind = JsonValue::Obj;
      for (const auto& c : columns->fields) row.set(c.first) = c.second.items[size_t(r)];
      const JsonValue* vec = nullptr;
      JsonValue named;
      std::string error;
      if (field.empty()) {
        vec = first_vec(row, used, "");
      } else if (lookup(ran.snapshots[0], path + "[" + std::to_string(r) + "]." + field, named, error)) {
        used = field;
        vec = &named;
      }
      if (vec != nullptr) dots.push_back({vec->items[0].number(), vec->items[2].number()});
    }
    Image im(320, 320);
    double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300};
    for (auto& d : dots) {
      for (int k = 0; k < 2; k += 1) {
        lo[k] = std::min(lo[k], d[size_t(k)]);
        hi[k] = std::max(hi[k], d[size_t(k)]);
      }
    }
    double span = std::max(std::max(hi[0] - lo[0], hi[1] - lo[1]), 1e-9);
    for (auto& d : dots) {
      int x = 12 + int((d[0] - lo[0]) / span * 296), y = 308 - int((d[1] - lo[1]) / span * 296);
      for (int dy = -2; dy <= 2; dy += 1) {
        for (int dx = -2; dx <= 2; dx += 1) im.put(x + dx, y + dy, 240, 200, 90);
      }
    }
    uint64_t pixels = fnv_bytes(im.rgb);
    std::string image = write_png(im, a, path + "-" + hex16(pixels));
    JsonValue out;
    out.set("path") = json_text(path);
    out.set("frame") = json_number(frame);
    out.set("count") = json_number(count);
    out.set("field") = json_text(used);
    out.set("image") = json_text(image);
    out.set("pixels") = json_text(hex16(pixels));
    if (a.json) std::puts(write_json(out).c_str());
    else std::printf("%s at frame %lld: %lld rows by %s\n%s\n", path.c_str(), frame, count, used.c_str(), image.c_str());
    return 0;
  }
  // A value over a run: a graph, and the same numbers as text.
  std::string one = path;
  if (path.find('[') == std::string::npos) {
    size_t dot = path.find('.');
    one = path.substr(0, dot) + "[" + a.opt("row", "0") + "]" + path.substr(dot);
  }
  long long every = std::max(1LL, frames / 240);
  std::vector<long long> at;
  for (long long f = 0; f <= frames; f += every) at.push_back(f);
  Ran ran;
  if (!play(slice, file, at, ran)) return tool_error(Code::MOL0614, file, "this run didn't finish", a.json);
  std::vector<double> values;
  std::vector<long long> kept;
  for (const JsonValue& snap : ran.snapshots) {
    JsonValue got;
    std::string error;
    if (!lookup(snap, one, got, error)) {
      if (error.find("rows") != std::string::npos) continue;  // A row that isn't there yet.
      return tool_error(Code::MOL0605, file, error, a.json);
    }
    bool number = true;
    double v = as_number(got, number);
    if (!number) return tool_error(Code::MOL0605, file, "`" + one + "` isn't a number, so it can't be a graph: name a field inside it", a.json);
    values.push_back(v);
    kept.push_back(snap.num("frame"));
  }
  if (values.empty()) return tool_error(Code::MOL0605, file, "`" + one + "` never exists in this run", a.json);
  double lo = *std::min_element(values.begin(), values.end()), hi = *std::max_element(values.begin(), values.end());
  Image im(480, 200);
  double span = hi > lo ? hi - lo : 1;
  for (size_t i = 1; i < values.size(); i += 1) {
    int x0 = int(8 + (i - 1) * 464 / std::max<size_t>(values.size() - 1, 1)), x1 = int(8 + i * 464 / std::max<size_t>(values.size() - 1, 1));
    int y0 = 192 - int((values[i - 1] - lo) / span * 184), y1 = 192 - int((values[i] - lo) / span * 184);
    im.line(x0, y0, x1, y1, 120, 210, 240);
  }
  uint64_t pixels = fnv_bytes(im.rgb);
  std::string image = write_png(im, a, "graph-" + hex16(pixels));
  JsonValue out;
  out.set("path") = json_text(one);
  out.set("frames") = json_number(frames);
  out.set("every") = json_number(every);
  out.set("image") = json_text(image);
  out.set("pixels") = json_text(hex16(pixels));
  JsonValue& series = out.set("series");
  series.kind = JsonValue::Arr;
  // At most 24 points in text: the picture holds the rest.
  size_t stride = std::max<size_t>(1, values.size() / 24);
  std::string lines;
  for (size_t i = 0; i < values.size(); i = i + stride < values.size() || i + 1 == values.size() ? i + stride : values.size() - 1) {
    char number[48];
    std::snprintf(number, sizeof(number), "%.6g", values[i]);
    JsonValue row;
    row.set("frame") = json_number(kept[i]);
    JsonValue& v = row.set("value");
    v.kind = JsonValue::Num;
    v.text = number;
    series.items.push_back(row);
    lines += "  " + std::to_string(kept[i]) + ": " + number + "\n";
  }
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s\n%s%s\n", one.c_str(), lines.c_str(), image.c_str());
  return 0;
}

int diff_run(const Args& a) {
  std::string file = a.opt("replay");
  bool ok = false;
  JsonValue replay;
  std::string text = read_file(file, &ok);
  if (!ok || !parse_json(text, replay)) return tool_error(Code::MOL0614, file, "can't read " + file, a.json);
  Slice now, old;
  int code = build_slice(replay_entry(file, replay), a.json, now);
  if (code != -1) return code;
  code = build_slice(a.opt("before"), a.json, old);
  if (code != -1) return code;
  std::vector<long long> at;
  long long frames = replay.num("frames");
  for (long long f = 0; f <= frames; f += 1) at.push_back(f);
  Ran a_run, b_run;
  bool played_old = play(old, file, at, a_run), played_now = play(now, file, at, b_run);
  JsonValue out;
  out.set("replay") = json_text(file);
  out.set("frames") = json_number(frames);
  size_t n = std::min(a_run.snapshots.size(), b_run.snapshots.size());
  long long split = -1;
  for (size_t i = 0; i < n; i += 1) {
    if (a_run.snapshots[i].str("digest") != b_run.snapshots[i].str("digest")) {
      split = static_cast<long long>(i);
      break;
    }
  }
  if (split < 0 && a_run.snapshots.size() != b_run.snapshots.size()) split = static_cast<long long>(n);
  out.set("same").kind = JsonValue::Bool;
  out.set("same").yes = split < 0 && played_old && played_now;
  JsonValue& list = out.set("changes");
  list.kind = JsonValue::Arr;
  long long shown = 0, total = 0;
  if (split >= 0 && size_t(split) < n) {
    out.set("firstFrame") = json_number(a_run.snapshots[size_t(split)].num("frame"));
    const JsonValue& x = a_run.snapshots[size_t(split)];
    const JsonValue& y = b_run.snapshots[size_t(split)];
    for (const JsonValue& t : x.find("tables")->items) {
      const JsonValue* other = nullptr;
      for (const JsonValue& u : y.find("tables")->items) {
        if (u.str("name") == t.str("name")) other = &u;
      }
      if (other == nullptr) continue;
      if (t.num("count") != other->num("count")) {
        total += 1;
        JsonValue v;
        v.set("table") = json_text(t.str("name"));
        v.set("column") = json_text("(rows)");
        v.set("before") = json_number(t.num("count"));
        v.set("now") = json_number(other->num("count"));
        list.items.push_back(v);
        shown += 1;
      }
      const JsonValue* c0 = t.find("columns");
      const JsonValue* c1 = other->find("columns");
      for (const auto& col : c0->fields) {
        const JsonValue* match = c1->find(col.first);
        if (match == nullptr) continue;
        size_t rows = std::min(col.second.items.size(), match->items.size());
        for (size_t r = 0; r < rows; r += 1) {
          if (write_json(col.second.items[r]) == write_json(match->items[r])) continue;
          total += 1;
          if (shown >= 12) continue;
          shown += 1;
          JsonValue v;
          v.set("table") = json_text(t.str("name"));
          v.set("row") = json_number(static_cast<long long>(r));
          v.set("column") = json_text(col.first);
          v.set("before") = col.second.items[r];
          v.set("now") = match->items[r];
          list.items.push_back(v);
        }
      }
    }
  }
  out.set("total") = json_number(total);
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else if (out.find("same")->yes) {
    std::printf("the same on all %lld frames\n", frames);
  } else {
    std::printf("first splits at frame %s, %lld values differ\n", out.find("firstFrame") != nullptr ? out.find("firstFrame")->text.c_str() : "?", total);
    for (const JsonValue& v : list.items) std::printf("  %s[%s].%s: %s -> %s\n", v.str("table").c_str(), v.find("row") != nullptr ? v.find("row")->text.c_str() : "", v.str("column").c_str(), write_json(*v.find("before")).c_str(), write_json(*v.find("now")).c_str());
  }
  return out.find("same")->yes ? 0 : 3;
}

int diff_recipe(const Args& a) {
  std::string where = project_path(a.plain, 1);
  RecipePath path = read_recipe_path(a.plain[0], a.named);
  RecipeRun now, old;
  int code = recipe_rows(where, path, a, now);
  if (code != 0) return code;
  code = recipe_rows(a.opt("before"), path, a, old);
  if (code != 0) return code;
  Mesh ni, oi;
  Image nim = draw_mesh(now.art, a.opt("view", "iso"), 320, ni), oim = draw_mesh(old.art, a.opt("view", "iso"), 320, oi);
  long long changed = 0;
  Image delta(320, 320);
  for (size_t i = 0; i < nim.rgb.size(); i += 3) {
    bool differs = nim.rgb[i] != oim.rgb[i] || nim.rgb[i + 1] != oim.rgb[i + 1] || nim.rgb[i + 2] != oim.rgb[i + 2];
    changed += differs;
    if (differs) {
      delta.rgb[i] = 255;
      delta.rgb[i + 1] = 60;
      delta.rgb[i + 2] = 60;
    } else {
      delta.rgb[i] = nim.rgb[i] / 2;
      delta.rgb[i + 1] = nim.rgb[i + 1] / 2;
      delta.rgb[i + 2] = nim.rgb[i + 2] / 2;
    }
  }
  std::map<std::string, std::string> before, after;
  for (const JsonValue& p : old.parts.items) before[p.str("path")] = p.str("digest");
  for (const JsonValue& p : now.parts.items) after[p.str("path")] = p.str("digest");
  JsonValue out;
  out.set("path") = json_text(a.plain[0]);
  out.set("pixelsChanged") = json_number(changed);
  JsonValue& list = out.set("parts");
  list.kind = JsonValue::Arr;
  auto add = [&](const std::string& name, const char* what) {
    JsonValue v;
    v.set("path") = json_text(name);
    v.set("change") = json_text(what);
    list.items.push_back(v);
  };
  for (const auto& [name, digest] : after) {
    auto hit = before.find(name);
    if (hit == before.end()) add(name, "added");
    else if (hit->second != digest) add(name, "changed");
  }
  for (const auto& [name, digest] : before) {
    if (after.count(name) == 0) add(name, "removed");
  }
  bool same = list.items.empty() && changed == 0;
  out.set("same").kind = JsonValue::Bool;
  out.set("same").yes = same;
  out.set("image") = json_text(write_png(delta, a, path.name + "-diff-" + hex16(fnv_bytes(delta.rgb))));
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    std::printf("%lld pixels changed, %zu parts\n", changed, list.items.size());
    for (const JsonValue& v : list.items) std::printf("  %s %s\n", v.str("change").c_str(), v.str("path").c_str());
    std::printf("%s\n", out.str("image").c_str());
  }
  return same ? 0 : 3;
}

}  // namespace

namespace {

std::string number_text(double v) {
  char b[64];
  std::snprintf(b, sizeof(b), "%.10g", v);
  return b;
}

std::string box_text(const std::vector<float>& art) {
  std::string out;
  const char* axis[3] = {"x", "y", "z"};
  for (size_t k = 0; k < 3; k += 1) {
    float lo = 1e30f, hi = -1e30f;
    for (size_t i = k; i < art.size(); i += kStride) {
      lo = std::min(lo, art[i]);
      hi = std::max(hi, art[i]);
    }
    char b[96];
    std::snprintf(b, sizeof(b), "%s%s %.5g..%.5g", k > 0 ? " " : "", axis[k], double(lo), double(hi));
    out += b;
  }
  return out;
}

}  // namespace

RecipeProbe recipe_probe;

// `try` on art: which number moves this part, and which value gives the pixels a report names. Nothing is edited.
int try_art(const Args& a) {
  std::string where = project_path(a.plain, 1);
  RecipePath path = read_recipe_path(a.plain[0], a.named);
  recipe_probe.on = true;
  std::string view = a.opt("view", "iso");
  RecipeRun base;
  int code = recipe_rows(where, path, a, base);
  recipe_probe.on = false;
  if (code != 0) return code;
  std::error_code ec;
  fs::path file = fs::temp_directory_path(ec) / ("molten-try-" + std::to_string(::getpid()) + ".bin");
  auto run = [&](const std::string& env, RecipeRun& out) {
    std::string output;
    FILE* pipe = popen(("exec 2>/dev/null; " + env + " " + shell_quote(recipe_probe.exe) + " " + shell_quote(file.string())).c_str(), "r");
    char buffer[4096];
    while (pipe != nullptr && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
    if (pipe == nullptr || pclose(pipe) != 0) return false;
    return read_rows(output, read_file(file.string()), path, out);
  };
  auto pixels_of = [&](const RecipeRun& r) {
    Mesh info;
    return hex16(fnv_bytes(draw_mesh(r.art, view, 320, info).rgb));
  };
  std::string fixed;
  for (const std::string& s : a.sets) fixed += (fixed.empty() ? "" : ";") + resolve_set(s, recipe_probe.numbers);
  if (!fixed.empty()) {
    base = RecipeRun{};
    if (!run("MOLTEN_TRY=" + shell_quote(fixed), base)) return tool_error(Code::MOL0601, where, "those values stop the recipe running", a.json);
  }
  std::string now = pixels_of(base), want = a.opt("pixels");
  JsonValue out;
  out.set("path") = json_text(a.plain[0]);
  out.set("pixels") = json_text(now);
  out.set("bounds") = json_text(box_text(base.art));
  out.set("matches").kind = JsonValue::Bool;
  out.set("matches").yes = !want.empty() && want == now;
  JsonValue& list = out.set("numbers");
  list.kind = JsonValue::Arr;
  JsonValue& hits = out.set("gives");
  hits.kind = JsonValue::Arr;
  std::set<std::string> seen;
  size_t tried = 0, crashed = 0;
  // --set plays that change. Searching is for when nothing's been chosen.
  for (const ProbeNumber& n : recipe_probe.numbers) {
    if (!a.sets.empty()) break;
    if (!seen.insert(n.key).second) continue;
    tried += 1;
    double trial = n.value == 0 ? 0.1 : n.value * 1.25;
    RecipeRun moved;
    std::string prefix = fixed.empty() ? "" : fixed + ";";
    if (!run("MOLTEN_TRY=" + shell_quote(prefix + n.key + "=" + number_text(trial)), moved)) {
      crashed += 1;
      continue;
    }
    std::string got = pixels_of(moved);
    if (got == now) continue;
    std::string changed;
    for (size_t i = 0; i < moved.parts.items.size() && i < base.parts.items.size(); i += 1) {
      if (moved.parts.items[i].str("digest") != base.parts.items[i].str("digest")) changed += (changed.empty() ? "" : ", ") + moved.parts.items[i].str("path");
    }
    JsonValue v;
    v.set("number") = json_text(n.key);
    v.set("written") = json_text(n.text);
    v.set("in") = json_text(n.in);
    v.set("line") = json_text(n.line);
    v.set("at1.25x") = json_text(box_text(moved.art));
    v.set("parts") = json_text(changed);
    list.items.push_back(v);
    if (want.empty() || n.kind == "bool") continue;
    // Two figures either side of what's written: round numbers are what people type.
    std::set<double> values;
    double top = n.value == 0 ? 1 : std::abs(n.value);
    for (double k = 0.1; k <= 8.0001; k += k < 1 ? 0.05 : k < 2 ? 0.1 : k < 4 ? 0.25 : 0.5) {
      char b[32];
      std::snprintf(b, sizeof(b), "%.2g", top * k);
      double value = std::strtod(b, nullptr);
      values.insert(n.value < 0 ? -value : value);
      std::snprintf(b, sizeof(b), "%.3g", top * k);
      value = std::strtod(b, nullptr);
      values.insert(n.value < 0 ? -value : value);
    }
    for (double value : values) {
      RecipeRun scan;
      if (!run("MOLTEN_TRY=" + shell_quote(prefix + n.key + "=" + number_text(value)), scan)) continue;
      if (pixels_of(scan) != want) continue;
      JsonValue h;
      h.set("number") = json_text(n.key);
      h.set("written") = json_text(n.text);
      h.set("value") = json_text(number_text(value));
      h.set("in") = json_text(n.in);
      h.set("line") = json_text(n.line);
      hits.items.push_back(h);
      break;
    }
  }
  fs::remove(file, ec);
  out.set("tried") = json_number(static_cast<long long>(tried));
  out.set("crashed") = json_number(static_cast<long long>(crashed));
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  std::printf("%s: pixels %s, %s%s\n", a.plain[0].c_str(), now.c_str(), out.str("bounds").c_str(), want.empty() ? "" : want == now ? ", as wanted" : ", not as wanted");
  for (const JsonValue& h : hits.items) std::printf("  gives %s: %s %s = %s  (%s) [%s]\n", want.c_str(), h.str("number").c_str(), h.str("written").c_str(), h.str("value").c_str(), h.str("in").c_str(), h.str("line").c_str());
  if (!a.sets.empty()) return 0;
  std::printf("%zu of %zu numbers move it%s:\n", list.items.size(), tried, crashed > 0 ? (" (" + std::to_string(crashed) + " stopped the recipe when changed, and aren't listed)").c_str() : "");
  size_t shown = 0;
  for (const JsonValue& v : list.items) {
    if (shown >= 24) {
      std::printf("  and %zu more: --json\n", list.items.size() - shown);
      break;
    }
    shown += 1;
    std::printf("  %s %s  (%s)  x1.25: %s  parts: %s  [%s]\n", v.str("number").c_str(), v.str("written").c_str(), v.str("in").c_str(), v.str("at1.25x").c_str(), v.str("parts").c_str(), v.str("line").substr(0, 100).c_str());
  }
  return 0;
}

bool see_pixels(const std::string& entry, const std::string& path, const std::string& view, std::string& pixels, std::string& error) {
  Args quiet;
  quiet.json = true;
  RecipePath wanted = read_recipe_path(path, {});
  RecipeRun run;
  fflush(stdout);
  int saved = dup(1);
  FILE* null = std::freopen("/dev/null", "w", stdout);
  int code = recipe_rows(entry, wanted, quiet, run);
  fflush(stdout);
  dup2(saved, 1);
  close(saved);
  (void)null;
  if (code != 0) {
    error = "that path doesn't draw";
    return false;
  }
  Mesh info;
  pixels = hex16(fnv_bytes(draw_mesh(run.art, view, 320, info).rgb));
  return true;
}

// A thumbnail for `molten assets`: the part or recipe at `path`, drawn iso at 128 pixels, into `png`. Quiet, as see_pixels.
bool see_thumbnail(const std::string& entry, const std::string& path, const std::string& png, std::string& pixels, std::string& error) {
  Args quiet;
  quiet.json = true;
  quiet.out = png;
  RecipePath wanted = read_recipe_path(path, {});
  RecipeRun run;
  fflush(stdout);
  int saved = dup(1);
  FILE* null = std::freopen("/dev/null", "w", stdout);
  int code = recipe_rows(entry, wanted, quiet, run);
  fflush(stdout);
  dup2(saved, 1);
  close(saved);
  (void)null;
  if (code != 0) {
    error = "`" + path + "` doesn't draw: `molten see " + path + "` says why";
    return false;
  }
  Mesh info;
  Image im = draw_mesh(run.art, "iso", 128, info);
  pixels = hex16(fnv_bytes(im.rgb));
  write_png(im, quiet, "");
  return true;
}

int recipe_mesh(const std::string& where, const std::string& name, const std::vector<std::pair<std::string, std::string>>& args, const Args& a, std::vector<float>& art, std::vector<double>& colours) {
  RecipePath path;
  path.name = name;
  path.args = args;
  RecipeRun run;
  int code = recipe_rows(where, path, a, run);
  art = std::move(run.art);
  colours = std::move(run.colours);
  return code;
}

int run_see(const Args& a) {
  if (!a.bad.empty() || a.plain.empty() || a.plain.size() > 2) return usage("see takes a path, as gun.barrel or Ship.heat with --replay FILE", a.json);
  return a.opt("replay").empty() ? see_recipe(a) : see_run(a);
}

int run_diff(const Args& a) {
  if (!a.bad.empty() || a.opt("before").empty()) return usage("diff takes --before OLD, with --replay FILE or a recipe path", a.json);
  if (!a.opt("replay").empty()) return diff_run(a);
  if (a.plain.empty()) return usage("diff takes a recipe path or --replay FILE", a.json);
  return diff_recipe(a);
}

}  // namespace molten
