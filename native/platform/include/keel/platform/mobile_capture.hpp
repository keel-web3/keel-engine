// Opt-in mobile App capture: bounded requests, native texture readback, and a completion receipt.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "keel/exact/raster.hpp"
#include "keel/gpu/gfx.hpp"
#include "keel/platform/atomic_file.hpp"

namespace keel::platform::mobile_capture {

struct Request {
  int width = 0, height = 0;
  std::vector<long long> ticks;
};

inline bool number(std::string_view text, long long max, long long& value) {
  if (text.empty()) return false;
  value = 0;
  for (char c : text) {
    if (c < '0' || c > '9' || value > (max - (c - '0')) / 10) return false;
    value = value * 10 + (c - '0');
  }
  return value <= max;
}

inline bool parse(std::string_view ticks, std::string_view width, std::string_view height, Request& request, std::string& why) {
  request = {};
  why.clear();
  long long w = 0, h = 0;
  if (!number(width, 4096, w) || !number(height, 4096, h) || w == 0 || h == 0) {
    why = "width and height must be integers from 1 to 4096";
    return false;
  }
  request.width = int(w), request.height = int(h);
  while (true) {
    const auto comma = ticks.find(',');
    long long tick = 0;
    if (!number(ticks.substr(0, comma), 1000000, tick) || (!request.ticks.empty() && tick <= request.ticks.back())) {
      why = "ticks must be strictly increasing integers from 0 to 1000000";
      return false;
    }
    request.ticks.push_back(tick);
    if (request.ticks.size() > 1000 || std::uint64_t(w) * std::uint64_t(h) * request.ticks.size() > 268435456ULL) {
      why = "capture exceeds the frame or total pixel limit";
      return false;
    }
    if (comma == std::string_view::npos) break;
    ticks.remove_prefix(comma + 1);
  }
  return true;
}

inline bool basename(std::string_view name) {
  return !name.empty() && name != "." && name != ".." && name.find('/') == name.npos && name.find('\\') == name.npos;
}

inline bool read_input(const std::filesystem::path& path, std::string& text, std::string& why) {
  text.clear();
  why.clear();
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) { why = "input replay cannot be opened"; return false; }
  const auto size = in.tellg();
  if (size <= 0 || size > 8 * 1024 * 1024) { why = "input replay is empty or exceeds 8 MiB"; return false; }
  text.resize(std::size_t(size));
  in.seekg(0);
  if (!in.read(text.data(), std::streamsize(size))) { text.clear(); why = "input replay could not be read"; return false; }
  return true;
}

inline std::string json_string(std::string_view s) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') out += '\\', out += char(c);
    else if (c < 32) out += "\\u00", out += hex[c >> 4], out += hex[c & 15];
    else out += char(c);
  }
  return out + "\"";
}

struct Receipt {
  Request request;
  std::string target, renderer;
  std::vector<long long> frames;
  std::string error;

  std::string json() const {
    std::string out = "{\"schema\":\"keel-mobile-capture@1\",\"ok\":" + std::string(error.empty() ? "true" : "false") +
        ",\"target\":" + json_string(target) + ",\"renderer\":" + json_string(renderer) + ",\"width\":" + std::to_string(request.width) +
        ",\"height\":" + std::to_string(request.height) + ",\"frames\":[";
    for (std::size_t i = 0; i < frames.size(); ++i) {
      if (i) out += ',';
      const std::string tick = std::to_string(frames[i]);
      out += "{\"tick\":" + tick + ",\"file\":\"frame-" + tick + ".png\",\"camera\":null,\"objects\":[],\"visibility\":\"unknown\",\"errors\":[]}";
    }
    out += "],\"errors\":[";
    if (!error.empty()) out += json_string(error);
    return out + "]}\n";
  }
  bool write(const std::filesystem::path& directory, std::string& why) const {
    return write_atomic(directory / "capture.json", json(), why);
  }
};

inline bool save_frame(gpu::Gfx& gfx, gpu::Texture picture, const std::filesystem::path& directory, Receipt& receipt, long long tick) {
  if (picture == nullptr) {
    receipt.error = "the app returned no picture at tick " + std::to_string(tick);
    return false;
  }
  gfx.finish();
  std::vector<std::uint8_t> rgba;
  if (!gfx.read_rgba8(picture, rgba, true) || rgba.size() != std::size_t(receipt.request.width) * std::size_t(receipt.request.height) * 4) {
    receipt.error = "native texture readback failed at tick " + std::to_string(tick);
    return false;
  }
  const auto png = exact::png_of(rgba, receipt.request.width, receipt.request.height);
  std::string why;
  const auto path = directory / ("frame-" + std::to_string(tick) + ".png");
  if (png.empty() || !write_atomic(path, std::string_view(reinterpret_cast<const char*>(png.data()), png.size()), why)) {
    receipt.error = "cannot write frame at tick " + std::to_string(tick) + ": " + why;
    return false;
  }
  receipt.frames.push_back(tick);
  return true;
}

}  // namespace keel::platform::mobile_capture
