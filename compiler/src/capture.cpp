// Capture builds are isolated from the shipping builders and use the game's normal App glue.
#include "capture.hpp"

#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
#include <set>

#include "diag.hpp"
#include "lower_ts.hpp"
#include "project_file.hpp"
#include "states.hpp"
#include "target.hpp"
#include "target_tools.hpp"
#include "targets.hpp"
#include "tiles16.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;
namespace molten {
namespace {
JsonValue boolean(bool b) {
  JsonValue v;
  v.kind = JsonValue::Bool;
  v.yes = b;
  return v;
}
JsonValue array() {
  JsonValue v;
  v.kind = JsonValue::Arr;
  return v;
}
JsonValue object() {
  JsonValue v;
  v.kind = JsonValue::Obj;
  return v;
}
bool integer(const std::string& s, long long& n, long long max) {
  if (s.empty())
    return false;
  auto r = std::from_chars(s.data(), s.data() + s.size(), n);
  return r.ec == std::errc() && r.ptr == s.data() + s.size() && n >= 0 && n <= max;
}
bool write_file(const fs::path& p, const std::string& s) {
  std::ofstream f(p, std::ios::binary);
  f.write(s.data(), std::streamsize(s.size()));
  f.close();
  return bool(f);
}
uint32_t u32(const std::string& s, size_t p) {
  return (uint32_t(uint8_t(s[p])) << 24) | (uint32_t(uint8_t(s[p + 1])) << 16) | (uint32_t(uint8_t(s[p + 2])) << 8) | uint8_t(s[p + 3]);
}
void put32(std::string& s, uint32_t n) {
  for (int i = 24; i >= 0; i -= 8) s.push_back(char(n >> i));
}
void put16(std::string& s, uint16_t n) {
  s.push_back(char(n >> 8));
  s.push_back(char(n));
}
uint32_t crc(const char* p, size_t n) {
  uint32_t c = 0xffffffffu;
  for (size_t i = 0; i < n; ++i) {
    c ^= uint8_t(p[i]);
    for (int j = 0; j < 8; ++j) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
  }
  return ~c;
}
void chunk(std::string& out, const char* type, const std::string& data) {
  put32(out, uint32_t(data.size()));
  size_t start = out.size();
  out.append(type, 4);
  out += data;
  put32(out, crc(out.data() + start, 4 + data.size()));
}
// Copy the compressed PNG streams unchanged. Each frame must use the same IHDR and palette.
bool apng(const std::vector<std::string>& paths, int width, int height, int fps, const fs::path& out, std::string& error) {
  std::string result = "\x89PNG\r\n\x1a\n", ihdr, common;
  uint32_t seq = 0;
  for (size_t frame = 0; frame < paths.size(); ++frame) {
    bool ok = false;
    std::string png = read_file(paths[frame], &ok);
    if (!ok || png.size() < 33 || png.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) != 0 || png.size() > 128u * 1024 * 1024) {
      error = "invalid or oversized PNG frame";
      return false;
    }
    size_t pos = 8;
    std::string header, prefix, pixels;
    bool end = false, data = false, after_data = false;
    while (pos + 12 <= png.size()) {
      uint32_t n = u32(png, pos);
      if (n > png.size() - pos - 12) {
        error = "truncated PNG chunk";
        return false;
      }
      std::string type = png.substr(pos + 4, 4), body = png.substr(pos + 8, n);
      if (crc(png.data() + pos + 4, size_t(n) + 4) != u32(png, pos + 8 + n)) {
        error = "PNG CRC mismatch";
        return false;
      }
      if (type == "IHDR") {
        if (pos != 8 || n != 13 || u32(body, 0) != uint32_t(width) || u32(body, 4) != uint32_t(height)) {
          error = "PNG dimensions or header mismatch";
          return false;
        }
        header = body;
      } else if (type == "IDAT") {
        if (after_data) {
          error = "nonconsecutive PNG data";
          return false;
        }
        data = true;
        pixels += body;
      } else if (type == "IEND") {
        end = n == 0 && pos + 12 == png.size();
        break;
      } else if (type == "acTL" || type == "fcTL" || type == "fdAT") {
        error = "animated input PNG unsupported";
        return false;
      } else if (!data)
        prefix += png.substr(pos, size_t(n) + 12);
      else {
        after_data = true;
        if ((uint8_t(type[0]) & 32) == 0) {
          error = "unsupported critical PNG chunk";
          return false;
        }
      }
      pos += size_t(n) + 12;
    }
    if (!end || !data || header.empty()) {
      error = "incomplete PNG";
      return false;
    }
    if (!frame) {
      ihdr = header;
      common = prefix;
      chunk(result, "IHDR", header);
      result += prefix;
      std::string actl;
      put32(actl, uint32_t(paths.size()));
      put32(actl, 0);
      chunk(result, "acTL", actl);
    } else if (header != ihdr || prefix != common) {
      error = "PNG frames have different formats or palettes";
      return false;
    }
    std::string control;
    put32(control, seq++);
    put32(control, width);
    put32(control, height);
    put32(control, 0);
    put32(control, 0);
    put16(control, 1);
    put16(control, uint16_t(fps));
    control.push_back(0);
    control.push_back(0);
    chunk(result, "fcTL", control);
    if (!frame)
      chunk(result, "IDAT", pixels);
    else {
      std::string fd;
      put32(fd, seq++);
      fd += pixels;
      chunk(result, "fdAT", fd);
    }
  }
  chunk(result, "IEND", "");
  std::string pattern = (out.parent_path() / ".molten-apng-XXXXXX").string();
  std::vector<char> name(pattern.begin(), pattern.end());
  name.push_back(0);
  int fd = mkstemp(name.data());
  if (fd < 0) {
    error = "could not create APNG temporary file";
    return false;
  }
  close(fd);
  const fs::path temporary(name.data());
  std::error_code ec;
  if (!write_file(temporary, result)) {
    fs::remove(temporary, ec);
    error = "could not write APNG";
    return false;
  }
  fs::rename(temporary, out, ec);
  if (ec) {
    fs::remove(temporary, ec);
    error = "could not replace APNG";
    return false;
  }
  return true;
}
// Keep the build's structured diagnostics while leaving stdout to the capture summary.
bool capture_build_output(const std::function<int()>& build, int& code, std::string& text) {
  FILE* file = std::tmpfile();
  if (!file)
    return false;
  std::fflush(stdout);
  int saved = dup(STDOUT_FILENO);
  if (saved < 0 || dup2(fileno(file), STDOUT_FILENO) < 0) {
    if (saved >= 0)
      close(saved);
    std::fclose(file);
    return false;
  }
  code = build();
  std::fflush(stdout);
  bool restored = dup2(saved, STDOUT_FILENO) >= 0;
  close(saved);
  std::rewind(file);
  char buffer[4096];
  size_t count;
  while ((count = std::fread(buffer, 1, sizeof buffer, file)) != 0) text.append(buffer, count);
  std::fclose(file);
  return restored;
}
struct Temp {
  fs::path path;
  ~Temp() {
    std::error_code ec;
    if (!path.empty())
      fs::remove_all(path, ec);
  }
};
struct ScopedEnv {
  std::string name, before;
  bool had = false, changed = false;
  ScopedEnv(const char* key, const char* value) : name(key) {
    if (const char* old = std::getenv(key)) { had = true; before = old; }
    changed = setenv(key, value, 1) == 0;
  }
  ~ScopedEnv() {
    if (!changed) return;
    if (had) setenv(name.c_str(), before.c_str(), 1);
    else unsetenv(name.c_str());
  }
};
}  // namespace
int run_capture(int argc, char** argv) {
  bool recording = std::string(argv[1]) == "record", json = false, exact = false;
  std::map<std::string, std::string> opts;
  std::string entry, error;
  std::set<std::string> flags = {"--at",     "--size",   "--target", "--tape", "--replay", "--input", "--seed",
                                 "--camera", "--object", "--from",   "--to",   "--every",  "--fps",   "-o"};
  for (int i = 2; i < argc; ++i) {
    std::string s = argv[i];
    if (s == "--json")
      json = true;
  }
  JsonValue answer = object();
  answer.set("schema") = json_text("molten-capture@1");
  answer.set("ok") = boolean(false);
  answer.set("entry") = json_text("");
  answer.set("target") = json_text("native");
  answer.set("exact") = boolean(false);
  answer.set("width") = json_number(640);
  answer.set("height") = json_number(360);
  answer.set("frames") = array();
  answer.set("errors") = array();
  auto add_diagnostic = [&](const std::string& why) {
    const CatalogEntry& catalog = catalog_entry(Code::MOL1501);
    JsonValue diagnostic = object();
    diagnostic.set("code") = json_text(catalog.name);
    diagnostic.set("severity") = json_text("error");
    diagnostic.set("file") = json_text(entry);
    JsonValue span = object();
    span.set("line") = json_number(1);
    span.set("col") = json_number(1);
    span.set("endLine") = json_number(1);
    span.set("endCol") = json_number(1);
    diagnostic.set("span") = span;
    diagnostic.set("title") = json_text(catalog.title);
    diagnostic.set("message") = json_text(why);
    diagnostic.set("why") = json_text(catalog.why);
    diagnostic.set("fix") = json_text(catalog.fix);
    diagnostic.set("safe") = boolean(catalog.safe);
    const JsonValue* existing = answer.find("diagnostics");
    if (!existing || existing->kind != JsonValue::Arr)
      answer.set("diagnostics") = array();
    answer.set("diagnostics").items.push_back(diagnostic);
  };
  auto fail = [&](const std::string& why, const char* stage = "input") {
    answer.set("ok") = boolean(false);
    answer.set("code") = json_text(catalog_entry(Code::MOL1501).name);
    answer.set("stage") = json_text(stage);
    add_diagnostic(why);
    answer.set("errors") = array();
    answer.set("errors").items.push_back(json_text(why));
    if (json)
      std::puts(write_json(answer).c_str());
    else {
      const CatalogEntry& catalog = catalog_entry(Code::MOL1501);
      std::fprintf(stderr, "%s: %s\n  why: %s\n  fix: %s\n", catalog.name, why.c_str(), catalog.why, catalog.fix);
    }
    return 1;
  };
  for (int i = 2; i < argc; ++i) {
    std::string s = argv[i];
    if (s == "--json")
      continue;
    if (s == "--exact") {
      if (exact)
        return fail("duplicate --exact");
      exact = true;
    } else if (flags.count(s)) {
      if (i + 1 == argc || opts.count(s))
        return fail("missing or duplicate option " + s);
      opts[s] = argv[++i];
    } else if (!s.empty() && s[0] == '-')
      return fail("unknown option " + s);
    else if (entry.empty())
      entry = s;
    else
      return fail("expected one entry");
  }
  answer.set("entry") = json_text(entry);
  answer.set("target") = json_text(opts.count("--target") ? opts["--target"] : "native");
  answer.set("exact") = boolean(exact);
  if (entry.empty() || !opts.count("-o") || opts["-o"].empty())
    return fail("entry and -o directory are required");
  const std::string target = opts.count("--target") ? opts["--target"] : "native";
  const bool browser = target == "browser" || target == "web";
  const bool ares = target == "nes" || target == "sms" || target == "gg";
  const bool mobile = target == "ios" || target == "android";
  const TargetProfile* desktop_profile = target_list().find(target);
  const bool desktop = target == "mac" || target == "steam-linux" ||
                       (desktop_profile && desktop_profile->builder == "cmake-native" &&
                        (desktop_profile->tester == "native" || desktop_profile->tester == "mac-app" ||
                         desktop_profile->tester == "windows-pc") && desktop_profile->facts.str("draws") == "gpu-modern");
  if (desktop && !desktop_profile)
    return fail("target profile is not installed: " + target, "build");
  if (desktop && desktop_profile->builder == "none")
    return fail("target profile has no build backend: " + target, "build");
  const bool tester_route = target == "gb" || target == "gbc" || target == "gba" || target == "md" ||
                            target == "snes" || target == "n64" || target == "ds" || target == "ps1" || target == "psp" ||
                            target == "gamecube" || target == "wii" || target == "3ds" || target == "new3ds" || target == "dreamcast" ||
                            target == "wiiu" || target == "ps3" || target == "ps2" || target == "xbox" || target == "xbox360";
  if (target != "native" && !browser && !ares && !tester_route && !desktop && !mobile)
    return fail("unsupported capture target: " + target + "; see molten targets for installed profiles");
  if (browser && exact)
    return fail("browser exact capture is not supported");
  if (browser && (opts.count("--tape") || opts.count("--replay")))
    return fail("browser tape capture is not supported");
  if (browser && (opts.count("--camera") || opts.count("--object")))
    return fail("browser camera and object capture are not supported");
  if (ares && exact)
    return fail("ares exact capture is not supported");
  if (ares && (opts.count("--tape") || opts.count("--replay")))
    return fail("ares play tape capture is not supported");
  if (ares && (opts.count("--camera") || opts.count("--object")))
    return fail("ares camera and object capture are not supported");
  if (ares && opts.count("--seed") && !opts.count("--input"))
    return fail("ares seed overrides require a matching scripted input");
  if (mobile && exact)
    return fail("exact capture is not supported by mobile App capture");
  if (mobile && (opts.count("--tape") || opts.count("--replay")))
    return fail("mobile play tape capture is not supported");
  if (mobile && (opts.count("--camera") || opts.count("--object")))
    return fail("mobile camera and object capture are not supported");
  if (mobile && opts.count("--seed"))
    return fail("mobile capture does not support a seed override; input carries its own seed");
  if (mobile) {
    const char* jobs = std::getenv("KEEL_JOBS");
    long long count = 0;
    if (jobs && *jobs && (!integer(jobs, count, 256) || !count))
      return fail("invalid KEEL_JOBS");
  }
  if (tester_route && exact)
    return fail("exact capture is not proven for this tester");
  if (tester_route && opts.count("--seed"))
    return fail("seed override is not supported by this tester route");
  if (tester_route && (opts.count("--camera") || opts.count("--object")))
    return fail("camera and object capture are not supported by this tester route");
  if (target == "ps1" && (opts.count("--tape") || opts.count("--replay")))
    return fail(target + " controller tape is not supported by this tester route");
  if ((opts.count("--tape") + opts.count("--replay") + opts.count("--input")) > 1)
    return fail("choose one of --tape, --replay and --input");
  if (opts.count("--camera") && opts.count("--object"))
    return fail("choose either --camera or --object");
  if (recording && opts.count("--at"))
    return fail("--at is for shot");
  if (!recording && (opts.count("--from") || opts.count("--to") || opts.count("--every") || opts.count("--fps")))
    return fail("range and fps options are for record");
  const bool auto_size = (ares || tester_route) && !opts.count("--size");
  long long w = auto_size ? 0 : 640, h = auto_size ? 0 : 360, seed = 0, fps = 30;
  std::string size = opts.count("--size") ? opts["--size"] : "640x360";
  size_t x = size.find('x');
  if (!auto_size && (x == std::string::npos || !integer(size.substr(0, x), w, 4096) || !integer(size.substr(x + 1), h, 4096) || !w || !h ||
                     w * h > 16777216))
    return fail("size must be 1..4096 by 1..4096");
  if (opts.count("--seed") && !integer(opts["--seed"], seed, 4294967295))
    return fail("seed must be an integer from 0 to 4294967295");
  std::vector<long long> ticks;
  if (recording) {
    long long from = 0, to = 0, every = 1;
    if (!opts.count("--to") || (opts.count("--from") && !integer(opts["--from"], from, 1000000)) || !integer(opts["--to"], to, 1000000) ||
        (opts.count("--every") && !integer(opts["--every"], every, 1000000)) || !every || from > to ||
        (opts.count("--fps") && !integer(opts["--fps"], fps, 240)) || !fps || (to - from) / every + 1 > 1000)
      return fail("invalid record range (ticks 0..1000000), frame count (maximum 1000), or fps (1..240)");
    for (long long t = from; t <= to; t += every) ticks.push_back(t);
  } else {
    std::string at = opts.count("--at") ? opts["--at"] : "0";
    size_t start = 0;
    do {
      size_t end = at.find(',', start);
      long long t;
      if (!integer(at.substr(start, end == std::string::npos ? end : end - start), t, 1000000))
        return fail("invalid --at tick; ticks must be integers from 0 to 1000000");
      ticks.push_back(t);
      if (ticks.size() > 1000)
        return fail("at most 1000 frames are allowed");
      if (end == std::string::npos)
        break;
      start = end + 1;
    } while (true);
    std::sort(ticks.begin(), ticks.end());
    if (std::unique(ticks.begin(), ticks.end()) != ticks.end())
      return fail("duplicate ticks are not allowed");
  }
  if (ares) {
    long long total = 0;
    for (auto tick : ticks) total += tick;
    if (ticks.front() == 0)
      return fail("ares capture begins at video frame 1; frame 0 is unavailable");
    if (total > 100000)
      return fail("ares capture exceeds the 100000 video-frame execution budget");
  }
  if (tester_route && ticks.size() > 64)
    return fail("this tester accepts at most 64 frames, fields or presentations");
  if (uint64_t(w) * uint64_t(h) * ticks.size() > 268435456ull)
    return fail("capture exceeds the 268435456 pixel frame budget");
  std::error_code ec;
  fs::path source = fs::absolute(entry, ec);
  if (ec || !fs::exists(source))
    return fail("entry does not exist");
  if (fs::is_directory(source)) {
    ProjectFile p = find_project_file(source.string());
    if (!p.error.empty() || p.entry.empty())
      return fail("project has no valid entry");
    source = fs::absolute(p.entry, ec);
  }
  if (ec || !fs::is_regular_file(source))
    return fail("entry is not a file");
  fs::path output = fs::absolute(opts["-o"], ec);
  if (ec)
    return fail("invalid output directory");
  fs::create_directories(output, ec);
  if (ec || !fs::is_directory(output))
    return fail("cannot create output directory");
  answer.set("entry") = json_text(source.string());
  answer.set("target") = json_text(target);
  answer.set("exact") = boolean(exact);
  answer.set("width") = json_number(w);
  answer.set("height") = json_number(h);
  // Scripted inputs carry their own seed unless the caller explicitly chooses one.
  if (opts.count("--input")) {
    if (mobile) {
      const auto bytes = fs::file_size(opts["--input"], ec);
      if (ec || bytes > 8 * 1024 * 1024) return fail("mobile input is missing or exceeds 8 MiB");
    }
    bool ok = false;
    std::string text = read_file(opts["--input"], &ok);
    JsonValue input;
    if (!ok || !parse_json(text, input) || input.str("schema") != "molten-replay@1")
      return fail("--input must be a molten-replay@1 JSON file");
    const JsonValue* value = input.find("seed");
    long long input_seed;
    if (!value || value->kind != JsonValue::Num || !integer(value->text, input_seed, 4294967295))
      return fail("input has an invalid seed");
    if (opts.count("--seed") && seed != input_seed)
      return fail("input and requested seeds differ");
    if (ares && (input.str("entry").empty() || input.str("target") != target))
      return fail("ares input must name this entry and target");
    if ((browser || ares || mobile) && !input.str("entry").empty()) {
      fs::path named = input.str("entry");
      if (named.is_relative())
        named = fs::absolute(opts["--input"]).parent_path() / named;
      std::error_code identity_error;
      fs::path expected = fs::weakly_canonical(source, identity_error);
      if (identity_error)
        return fail("cannot resolve capture entry identity");
      fs::path actual = fs::weakly_canonical(named, identity_error);
      if (identity_error || actual != expected)
        return fail("input entry does not match request entry");
    }
    if (ares) {
      const JsonValue* length = input.find("frames");
      long long count = 0;
      const JsonValue* events = input.find("inputs");
      if (!length || length->kind != JsonValue::Num || !integer(length->text, count, 65535) || !count || !events ||
          events->kind != JsonValue::Arr || events->items.size() > 4096)
        return fail("ares input needs 1..65535 replay frames and at most 4096 input changes");
      long long last = -1;
      for (const auto& event : events->items) {
        const JsonValue* frame = event.find("frame");
        const JsonValue* value = event.find("value");
        long long at = 0, pad = 0;
        if (event.str("set") != "input.pad" || !frame || frame->kind != JsonValue::Num || !integer(frame->text, at, count - 1) ||
            at < last || !value || value->kind != JsonValue::Num || !integer(value->text, pad, 255))
          return fail("ares input accepts ordered input.pad values from 0 to 255");
        last = at;
      }
    }
  }
  JsonValue request = object();
  request.set("entry") = json_text(source.string());
  // The App reference host accepts its own native route; the selected profile
  // is applied to the generated source and restored in the public summary.
  request.set("target") = json_text(desktop ? "native" : target);
  request.set("exact") = boolean(exact);
  if (!(tester_route && auto_size)) {
    request.set("width") = json_number(w);
    request.set("height") = json_number(h);
  }
  if (ares && auto_size)
    request.set("sizeAuto") = boolean(true);
  request.set("schema") = json_text("molten-capture-request@1");
  request.set("output") = json_text(output.string());
  if (opts.count("--seed"))
    request.set("seed") = json_number(seed);
  request.set("at") = array();
  for (auto t : ticks) request.set("at").items.push_back(json_number(t));
  for (const char* key : {"--tape", "--replay", "--input"})
    if (opts.count(key)) {
      fs::path p = fs::absolute(opts[key], ec);
      if (ec || !fs::is_regular_file(p))
        return fail(std::string(key) + " file does not exist");
      request.set(std::string(key) == "--input" ? "input" : "tape") = json_text(p.string());
    }
  if (target == "gamecube" || target == "wii" || target == "3ds" || target == "new3ds" || target == "dreamcast") {
    const char* tape_key = opts.count("--tape") ? "--tape" : opts.count("--replay") ? "--replay" : nullptr;
    if (tape_key) {
      bool tape_ok = false;
      JsonValue tape;
      const std::string text = read_file(opts[tape_key], &tape_ok);
      if (tape_ok && parse_json(text, tape) && tape.str("schema") == "keel-controller-tape@1") {
        const std::set<std::string> allowed = {"schema", "target", "rom", "tickDomain", "frames", "inputs"};
        for (const auto& [name, value] : tape.fields)
          if (!allowed.count(name))
            return fail("unsupported controller tape field " + name + "; only digital buttons are supported");
        if (const JsonValue* inputs = tape.find("inputs"); inputs && inputs->kind == JsonValue::Arr)
          for (const auto& event : inputs->items)
            for (const auto& [name, value] : event.fields)
              if (name != "frame" && name != "buttons")
                return fail("unsupported controller tape input field " + name + "; only digital buttons are supported");
      }
    }
  }
  for (const char* key : {"--camera", "--object"})
    if (opts.count(key)) {
      if (opts[key].empty())
        return fail(std::string(key) + " cannot be empty");
      request.set(std::string(key).substr(2)) = json_text(opts[key]);
    }
  const fs::path temp_root = fs::temp_directory_path(ec);
  if (ec)
    return fail("cannot find capture temporary directory", "build");
  std::string temp = (temp_root / "molten-capture-XXXXXX").string();
  char* made = mkdtemp(temp.data());
  if (!made)
    return fail("cannot create capture build directory", "build");
  Temp tempdir{made};
  fs::path generated = tempdir.path / "source";
  fs::create_directories(generated, ec);
  if (ec)
    return fail("cannot create generated source directory", "build");
  fs::path host;
  if (tester_route) {
    const fs::path dispatcher = fs::path(engine_folder()) / "compiler/testers/capture/run.mjs";
    if (!fs::is_regular_file(dispatcher))
      return fail("T04 capture dispatcher is not installed");
    if (target == "gb" || target == "gbc") {
      fs::path boot = fs::absolute(testers_folder() / "sameboy" / (target == "gb" ? "dmg_boot.bin" : "cgb_boot.bin"), ec);
      if (ec || !fs::is_regular_file(boot))
        return fail("owner-local SameBoy boot file is missing under KEEL_TESTERS_DIR/sameboy");
      request.set("boot") = json_text(boot.string());
    }
    if (target == "psp") {
      const char* assets_env = std::getenv("KEEL_CAPTURE_PPSSPP_ASSETS");
      const char* source_env = std::getenv("KEEL_CAPTURE_PPSSPP_SOURCE");
      fs::path assets;
      if (assets_env && *assets_env)
        assets = assets_env;
      else if (source_env && *source_env)
        assets = fs::path(source_env) / "assets";
      else {
        assets = testers_folder() / "ppsspp/src/assets";
        const char* only_env = std::getenv("KEEL_CAPTURE_ONLY_ENV");
        if (!fs::is_directory(assets / "flash0") && (!only_env || std::string(only_env) != "1"))
          assets = "/root/work/tools/fg/ppsspp/assets";
      }
      assets = fs::absolute(assets, ec);
      if (ec || !fs::is_directory(assets / "flash0"))
        return fail("PSP needs local PPSSPP assets/flash0; set KEEL_CAPTURE_PPSSPP_ASSETS or KEEL_CAPTURE_PPSSPP_SOURCE", "host");
      request.set("assets") = json_text(assets.string());
    }
    const char* configured = std::getenv("KEEL_CAPTURE_TESTERS_DIR");
    const fs::path tester_dir = configured && *configured ? fs::path(configured) : tools_folder() / "capture-testers";
    const char* family = target == "gba" ? "mgba" : target == "md" || target == "snes" ? "ares16" :
                         target == "n64" ? "ares-n64" : target == "ds" ? "melonds" : target == "psp" ? "ppsspp" :
                         target == "gamecube" || target == "wii" ? "dolphin" : target == "3ds" || target == "new3ds" ? "azahar" :
                         target == "dreamcast" ? "flycast" : target == "wiiu" ? "cemu" : target == "ps3" ? "rpcs3" :
                         target == "ps2" ? "pcsx2" : target == "xbox" ? "xemu" : target == "xbox360" ? "xenia" : "sameboy";
    const char* tester_name = target == "gba" ? "mgba_capture" : target == "md" || target == "snes" ? "ares16_capture" :
                              target == "n64" ? "ares_n64_capture" : target == "ds" ? "melonds_capture" : target == "psp" ? "ppsspp_capture" :
                              target == "gamecube" || target == "wii" ? "dolphin_capture" : target == "3ds" || target == "new3ds" ? "azahar_capture" :
                              target == "dreamcast" ? "flycast_capture" : target == "wiiu" ? "cemu_capture" : target == "ps3" ? "rpcs3_capture" :
                              target == "ps2" ? "pcsx2_capture" : target == "xbox" ? "xemu_capture" : target == "xbox360" ? "xenia_capture" : "sameboy_capture";
    fs::path tester = target == "ps1" ? dispatcher.parent_path() / "pcsx_capture.sh" : fs::absolute(tester_dir / tester_name, ec);
    if (target != "ps1" && (!fs::is_regular_file(tester) || access(tester.c_str(), X_OK) != 0)) {
      const fs::path setup = dispatcher.parent_path() / "setup.mjs";
      tester = tempdir.path / tester_name;
      int setup_status = 0;
      std::string setup_log = run_shell("node " + shell_quote(setup.string()) + " " + family + " " + shell_quote(tester.string()) + " 2>&1", setup_status);
      if (setup_status || !fs::is_regular_file(tester))
        return fail("could not set up " + std::string(family) + " capture tester: " + setup_log, "host");
    }
    if (ec || !fs::is_regular_file(tester) || access(tester.c_str(), X_OK) != 0)
      return fail("capture tester is unavailable", "host");
    if (target == "ps1") {
      const char* emulator = std::getenv("KEEL_CAPTURE_PS1_EMULATOR");
      const char* boot = std::getenv("KEEL_CAPTURE_PS1_BOOT");
      if (!emulator || !boot || !fs::is_regular_file(emulator) || !fs::is_regular_file(boot))
        return fail("PS1 needs owner-local KEEL_CAPTURE_PS1_EMULATOR and KEEL_CAPTURE_PS1_BOOT files", "host");
      request.set("emulator") = json_text(fs::absolute(emulator).string());
      request.set("boot") = json_text(fs::absolute(boot).string());
    }
    bool entry_ok = false;
    std::string entry_text = read_file(source.string(), &entry_ok);
    if (!entry_ok)
      return fail("cannot read console entry for identity checking");
    request.set("expectedSource") = json_text(sha256(entry_text));
    Args build;
    build.plain.push_back(source.string());
    build.target = target;
    build.out = generated.string();
    build.json = true;
    if (target == "dreamcast")
      build.opts["capture-debug-prefix-map"] = "1";
    if (opts.count("--input"))
      build.opts["replay"] = fs::absolute(opts["--input"]).string();
    int code = 0;
    std::string diagnostics;
    if (!capture_build_output([&] { return target == "gba" || target == "md" || target == "snes" ? run_build_tiles16(build) : run_build_target(build); }, code, diagnostics))
      return fail("cannot collect console build diagnostics");
    JsonValue result;
    if (!parse_json(diagnostics, result) || code) {
      if (const JsonValue* list = result.find("diagnostics"))
        answer.set("diagnostics") = *list;
      return fail("could not build the requested console ROM", "build");
    }
    fs::path rom = fs::absolute(result.str("rom"), ec);
    if (ec || !fs::is_regular_file(rom))
      return fail("console build did not return a ROM");
    request.set("rom") = json_text(rom.string());
    if (opts.count("--input")) {
      bool input_ok = false, rom_ok = false;
      std::string input_text = read_file(fs::absolute(opts["--input"]).string(), &input_ok);
      std::string rom_bytes = read_file(rom.string(), &rom_ok);
      if (!input_ok || !rom_ok)
        return fail("cannot hash embedded input or ROM");
      JsonValue receipt = object();
      receipt.set("schema") = json_text("molten-embedded-input@1");
      receipt.set("target") = json_text(target);
      receipt.set("entry") = json_text("sha256:" + sha256(entry_text));
      receipt.set("input") = json_text("sha256:" + sha256(input_text));
      receipt.set("rom") = json_text("sha256:" + sha256(rom_bytes));
      fs::path path = tempdir.path / "input-receipt.json";
      if (!write_file(path, write_json(receipt)))
        return fail("cannot write embedded input receipt");
      request.set("inputReceipt") = json_text(path.string());
    }
    request.set("tester") = json_text(tester.string());
    request.set("scratch") = json_text(tempdir.path.string());
    host = dispatcher;
  } else if (mobile) {
    ScopedEnv capture_env("KEEL_MOBILE_CAPTURE_BUILD", "1");
    if (!capture_env.changed) return fail("cannot configure mobile capture build", "build");
    ScopedEnv build_tmp("TMPDIR", tempdir.path.c_str());
    if (!build_tmp.changed) return fail("cannot scope mobile build temporary files", "build");
    const TargetList& list = target_list();
    const TargetProfile* profile = list.find(target);
    if (!profile)
      return fail("mobile target profile is not installed: " + target, "build");
    const Pack* pack = list.pack_of(*profile);
    const Builder* builder = builder_for(*profile, pack);
    std::string why;
    if (!builder || !builder->ready(*profile, pack, why))
      return fail("mobile build prerequisites are unavailable: " + (why.empty() ? target : why), "build");
    Args build;
    build.plain.push_back(source.string());
    build.target = target;
    build.out = generated.string();
    build.json = true;
    build.opts["mobile-capture"] = "1";
    if (opts.count("--input")) build.opts["replay"] = fs::absolute(opts["--input"]).string();
    int code = 0;
    std::string diagnostics;
    KeepActive keep_target;
    set_active_build(profile->cls, profile->id);
    if (!capture_build_output([&] { return run_build_target(build); }, code, diagnostics))
      return fail("cannot collect mobile build diagnostics", "build");
    JsonValue built;
    if (!parse_json(diagnostics, built) || code) {
      if (const JsonValue* list = built.find("diagnostics")) answer.set("diagnostics") = *list;
      return fail("could not build the requested mobile App", "build");
    }
    fs::path artifact = fs::absolute(built.str("rom"), ec);
    if (ec || !fs::exists(artifact)) return fail("mobile build did not return an App", "build");
    request.set("artifact") = json_text(artifact.string());
    request.set("scratch") = json_text(tempdir.path.string());
    host = fs::path(engine_folder()) / "compiler/testers/mobile/capture.mjs";
    if (!fs::is_regular_file(host)) return fail("mobile capture runner is not installed", "host");
  } else if (ares) {
    const TargetProfile* profile = target_list().find(target);
    if (!profile)
      return fail("target profile is unavailable");
    std::string tester_dir;
    if (const char* env = std::getenv("KEEL_TESTER_HOME"); env && *env)
      tester_dir = env;
    else
      tester_dir = installed_tool_dir(*profile, "tester");
    fs::path tester = fs::absolute(fs::path(tester_dir) / "ares_tester", ec);
    if (tester_dir.empty() || ec || !fs::is_regular_file(tester) || access(tester.c_str(), X_OK) != 0)
      return fail("ares tester is not installed; set KEEL_TESTER_HOME to the installed tester directory");
    Args build;
    build.plain.push_back(source.string());
    build.target = target;
    build.out = generated.string();
    build.json = true;
    if (opts.count("--input"))
      build.opts["replay"] = fs::absolute(opts["--input"]).string();
    int code = 0;
    std::string diagnostics;
    if (!capture_build_output([&] { return run_build_target(build); }, code, diagnostics))
      return fail("cannot collect console build diagnostics");
    JsonValue result;
    if (!parse_json(diagnostics, result) || code) {
      if (const JsonValue* list = result.find("diagnostics"))
        answer.set("diagnostics") = *list;
      return fail("could not build the requested console ROM", "build");
    }
    fs::path rom = fs::absolute(result.str("rom"), ec);
    if (ec || !fs::is_regular_file(rom))
      return fail("console build did not return a ROM");
    request.set("rom") = json_text(rom.string());
    request.set("tester") = json_text(tester.string());
    request.set("scratch") = json_text(tempdir.path.string());
    if (opts.count("--input")) {
      JsonValue input;
      parse_json(read_file(opts["--input"]), input);
      if (!input.str("rom").empty())
        request.set("expectedRom") = json_text(input.str("rom"));
    }
    host = fs::path(engine_folder()) / "compiler/testers/ares/capture.mjs";
  } else if (browser) {
    Args build;
    build.plain.push_back(source.string());
    build.out = generated.string();
    build.json = true;
    int code = 0;
    std::string diagnostics;
    if (!capture_build_output([&] { return run_build_browser(build); }, code, diagnostics))
      return fail("cannot collect browser build diagnostics");
    if (code) {
      JsonValue result;
      if (parse_json(diagnostics, result)) {
        if (const JsonValue* list = result.find("diagnostics"))
          answer.set("diagnostics") = *list;
      }
      return fail("could not build browser capture source", "build");
    }
    const fs::path chrome = fs::path(engine_folder()) / "compiler/testers/chrome";
    bool ok = false;
    std::string page = read_file((generated / "index.html").string(), &ok);
    const std::string hook = read_file((chrome / "capture-page.js").string());
    const std::string marker = "const saving = params.get('save')";
    const size_t pos = page.find(marker);
    const std::string play = "saving === 'trip' ? save_trip()";
    const size_t choice = page.find(play);
    if (!ok || hook.empty() || pos == std::string::npos || choice == std::string::npos)
      return fail("browser capture page is incompatible with this engine");
    page.replace(choice, play.size(), "params.has('capture_request') ? capture_frames() : " + play);
    page.insert(pos, hook + "\n");
    if (!write_file(generated / "index.html", page))
      return fail("cannot write browser capture page");
    host = chrome / "capture.mjs";
  } else {
    KeepActive keep_target;
    if (desktop)
      set_active_build(desktop_profile->cls, desktop_profile->id);
    Slice slice;
    std::map<std::string, std::string> files;
    int slice_code = 0;
    std::string diagnostics;
    if (!capture_build_output([&] { return slice_files(source.string(), true, slice, false, true, files); }, slice_code, diagnostics))
      return fail("cannot collect game build diagnostics", "build");
    if (slice_code != -1 || files.empty()) {
      JsonValue result;
      if (parse_json(diagnostics, result)) {
        if (const JsonValue* list = result.find("diagnostics"))
          answer.set("diagnostics") = *list;
      }
      return fail("could not generate game source", "build");
    }
    for (const auto& [name, content] : files)
      if (!write_file(generated / name, content))
        return fail("could not write generated game source", "build");
    const std::string start = start_json(source.string());
    if (!start.empty() && !write_file(generated / "start.json", start))
      return fail("could not write generated frame-zero inputs", "build");
    fs::path native = fs::path(engine_folder()) / "native";
    fs::path glue = fs::absolute(sidecar_path(source.string(), ".app.cpp"));
    if (const char* v = std::getenv("KEEL_APP_GLUE"); v && *v) {
      glue = fs::absolute(v);
      if (!fs::is_regular_file(glue))
        return fail("KEEL_APP_GLUE does not name a file");
    } else if (!fs::exists(glue))
      glue = native / "platform/ios/src/plain.app.cpp";
    const char* stub = std::getenv("MOLTEN_CAPTURE_TEST_HOST");
    if (stub && *stub)
      host = fs::absolute(stub);
    else {
      fs::path build = tempdir.path / "build";
      std::string flags = " -DCMAKE_BUILD_TYPE=Release -DKEEL_APP_SHOT=ON -DKEEL_BUILD_TESTS=OFF -DKEEL_BUILD_GPU=ON -DKEEL_GPU_SDL=OFF -DKEEL_APP_GLUE=" +
                          shell_quote(glue.string()) + " -DKEEL_APP_SOURCE=" + shell_quote(generated.string()) +
                          " -DKEEL_PRIVATE_DIR=" + shell_quote(private_folder());
      int status = 0;
      std::string log =
          run_shell("cmake -S " + shell_quote(native.string()) + " -B " + shell_quote(build.string()) + flags + " 2>&1", status);
      if (!log.empty())
        std::fputs(log.c_str(), stderr);
      if (status)
        return fail("native capture configuration failed", "build");
      const char* j = std::getenv("KEEL_JOBS");
      std::string jobs = j && *j ? j : "2";
      long long count;
      if (!integer(jobs, count, 256) || !count)
        return fail("invalid KEEL_JOBS");
      log = run_shell("cmake --build " + shell_quote(build.string()) + " --target keel_app_shot --parallel " + jobs + " 2>&1", status);
      if (!log.empty())
        std::fputs(log.c_str(), stderr);
      if (status)
        return fail("native capture build failed", "build");
      host = build / "platform/shot/keel_app_shot";
    }
  }
  fs::path req = tempdir.path / "request.json", summary = tempdir.path / "summary.json";
  if (!write_file(req, write_json(request)))
    return fail("cannot write capture request");
  int status = 0;
  std::string command = mobile                   ? "exec node " + shell_quote(host.string())
                        : browser                ? "node " + shell_quote(host.string()) + " " + shell_quote(generated.string())
                        : (ares || tester_route || mobile) ? "node " + shell_quote(host.string())
                                                 : shell_quote(host.string());
  std::string log = run_shell(command + " " + shell_quote(req.string()) + " " + shell_quote(summary.string()) + " 2>&1", status);
  if (!log.empty())
    std::fputs(log.c_str(), stderr);
  JsonValue got;
  if (!parse_json(read_file(summary.string()), got) || got.kind != JsonValue::Obj)
    return fail("capture host did not write a valid summary", "host");
  const JsonValue* success = got.find("ok");
  const JsonValue* frames = got.find("frames");
  if (status || !success || success->kind != JsonValue::Bool || !success->yes) {
    const JsonValue* errors = got.find("errors");
    answer.set("code") = json_text(catalog_entry(Code::MOL1501).name);
    answer.set("stage") = json_text("host");
    if (errors && errors->kind == JsonValue::Arr && !errors->items.empty())
      answer.set("errors") = *errors;
    else
      answer.set("errors").items.push_back(json_text("native host failed"));
    const JsonValue* details = answer.find("errors");
    add_diagnostic(details && !details->items.empty() ? details->items.front().text : "capture host failed");
    if (json)
      std::puts(write_json(answer).c_str());
    else {
      const CatalogEntry& catalog = catalog_entry(Code::MOL1501);
      std::fprintf(stderr, "%s: capture host failed\n  why: %s\n  fix: %s\n", catalog.name, catalog.why, catalog.fix);
    }
    return 1;
  }
  if (got.str("schema") != "molten-capture@1" || !frames || frames->kind != JsonValue::Arr || frames->items.size() != ticks.size())
    return fail("native capture returned an invalid frame summary");
  if (ares || tester_route) {
    const long long width = got.num("width", -1), height = got.num("height", -1);
    if (width < 1 || height < 1 || width > 4096 || height > 4096 || uint64_t(width) * uint64_t(height) * ticks.size() > 268435456ull)
      return fail("tester returned an invalid or oversized native raster");
    if (!auto_size && (width != w || height != h))
      return fail("tester returned a different raster size");
    w = width;
    h = height;
  }
  std::vector<std::string> paths;
  uint64_t total_pixels = 0;
  bool size_varies = false;
  for (size_t i = 0; i < ticks.size(); ++i) {
    const auto& f = frames->items[i];
    fs::path p = f.str("path");
    if (f.kind != JsonValue::Obj || f.num("tick", -1) != ticks[i] || !p.is_absolute() || !fs::is_regular_file(p))
      return fail("native capture returned a missing or incorrect frame");
    if (tester_route) {
      const long long fw = f.num("width", -1), fh = f.num("height", -1);
      if (fw < 1 || fh < 1 || fw > 4096 || fh > 4096)
        return fail("tester returned invalid frame dimensions", "host");
      total_pixels += uint64_t(fw) * uint64_t(fh);
      if (total_pixels > 268435456ull)
        return fail("tester frames exceed the pixel budget", "host");
      size_varies = size_varies || fw != w || fh != h;
    }
    paths.push_back(p.string());
  }
  if (recording && size_varies) {
    answer = got;
    return fail("recording frames have different native sizes; resizing is unsupported", "host");
  }
  if ((ares || tester_route) && auto_size)
    got.set("sizeSource") = json_text("tester-native");
  if (target == "dreamcast")
    got.set("romBuild") = json_text("capture-debug-prefix-mapped");
  if (desktop) {
    got.set("target") = json_text(target);
    got.set("route") = json_text("desktop-app-reference");
    got.set("profile") = json_text(desktop_profile->id);
  }
  answer = got;
  if (recording) {
    fs::path clip = output / "record.apng";
    if (!apng(paths, int(w), int(h), int(fps), clip, error))
      return fail(error);
    answer.set("clip") = json_text(clip.string());
    answer.set("fps") = json_number(fps);
  }
  if (json)
    std::puts(write_json(answer).c_str());
  else {
    for (const auto& p : paths) std::puts(p.c_str());
    if (recording)
      std::puts(answer.str("clip").c_str());
  }
  return 0;
}
}  // namespace molten
