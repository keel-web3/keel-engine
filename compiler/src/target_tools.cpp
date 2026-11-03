// `molten tools`, and installing a target's pinned toolchain and tester on first use. See target_tools.hpp.
#include "target_tools.hpp"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>

extern char** environ;

namespace fs = std::filesystem;

namespace molten {

std::string exe_path();

namespace {

// SHA-256 over a stream, so a large download is checked without holding it.
struct Sha256 {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  unsigned char block[64];
  size_t used = 0;
  uint64_t length = 0;

  static uint32_t rot(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
  void compress(const unsigned char* p) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74,
        0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d,
        0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e,
        0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
        0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; i += 1) w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i += 1) {
      uint32_t s0 = rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t v[8];
    std::copy(h, h + 8, v);
    for (int i = 0; i < 64; i += 1) {
      uint32_t s1 = rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25), ch = (v[4] & v[5]) ^ (~v[4] & v[6]), t1 = v[7] + s1 + ch + k[i] + w[i];
      uint32_t s0 = rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22), maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]), t2 = s0 + maj;
      v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i += 1) h[i] += v[i];
  }
  void add(const unsigned char* p, size_t n) {
    length += n;
    while (n > 0) {
      size_t take = std::min(n, size_t(64) - used);
      std::copy(p, p + take, block + used);
      used += take; p += take; n -= take;
      if (used == 64) { compress(block); used = 0; }
    }
  }
  std::string hex() {
    uint64_t bits = length * 8;
    unsigned char pad = 0x80, zero = 0;
    add(&pad, 1);
    while (used != 56) add(&zero, 1);
    unsigned char tail[8];
    for (int i = 0; i < 8; i += 1) tail[i] = static_cast<unsigned char>((bits >> ((7 - i) * 8)) & 255);
    add(tail, 8);
    char out[65];
    for (int i = 0; i < 8; i += 1) std::snprintf(out + i * 8, 9, "%08x", h[i]);
    return out;
  }
};

std::string file_sha256(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return "";
  Sha256 s;
  std::vector<char> buffer(1 << 20);
  while (in) {
    in.read(buffer.data(), std::streamsize(buffer.size()));
    s.add(reinterpret_cast<const unsigned char*>(buffer.data()), size_t(in.gcount()));
  }
  return s.hex();
}

std::string megabytes(long long bytes) {
  if (bytes < 0) return "size unknown";
  char out[32];
  std::snprintf(out, sizeof(out), "%.1f MB", double(bytes) / 1e6);
  return out;
}

bool safe_word(const std::string& s) {
  return !s.empty() && s != "." && s != ".." && std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'; });
}

// A recipe names an upstream release over https. Plain http only reaches this machine, for tests; pack: is a file inside
// the target's pack.
bool url_allowed(const std::string& url) {
  if (url.rfind("https://", 0) == 0) return true;
  if (url.rfind("pack:", 0) == 0) return url.find("..") == std::string::npos && url.size() > 5 && url[5] != '/';
  return url.rfind("http://127.0.0.1:", 0) == 0 || url.rfind("http://localhost:", 0) == 0;
}

std::string label_of(const ToolPin& p) { return p.name + " " + p.version; }

JsonValue tool_event(const char* kind, const ToolPin& p) {
  JsonValue v;
  v.set("event") = json_text(kind);
  v.set("tool") = json_text(p.id);
  v.set("version") = json_text(p.version);
  v.set("role") = json_text(p.role);
  return v;
}

JsonValue failure(const ToolPin* p, const std::string& kind, const std::string& message) {
  JsonValue v;
  v.set("event") = json_text("error");
  if (p != nullptr) {
    v.set("tool") = json_text(p->id);
    v.set("version") = json_text(p->version);
  }
  v.set("kind") = json_text(kind);
  v.set("message") = json_text(message);
  return v;
}

int rank(int code) { return code == kToolsFailed ? 4 : code == kToolsLocked ? 3 : code == kToolsNeedsFile ? 2 : code == kToolsElsewhere ? 1 : 0; }
int worse(int a, int b) { return rank(a) >= rank(b) ? a : b; }

bool has_command(const std::string& name) {
  int status = 0;
  run_shell("command -v " + shell_quote(name) + " >/dev/null 2>&1", status);
  return status == 0;
}

// The marker a whole install holds. Nothing without it is ever counted as installed.
const char* const kMarker = ".keel-tool.json";

// The file a whole install has on this machine: `check`, or this platform's when it's pinned by platform.
std::string check_of(const ToolPin& pin) {
  const std::string platform = tools_platform();
  auto at = pin.checks.find(platform);
  if (at == pin.checks.end() && (platform.rfind("darwin-", 0) == 0 || platform.rfind("linux-", 0) == 0)) at = pin.checks.find("unix");
  return at != pin.checks.end() ? at->second : pin.check;
}

bool marker_matches(const fs::path& dir, const ToolPin& pin, const std::vector<ToolFile>& files) {
  bool ok = false;
  std::string text = read_file((dir / kMarker).string(), &ok);
  JsonValue v;
  if (!ok || !parse_json(text, v) || v.str("format") != "keel-tool@1" || v.str("id") != pin.id || v.str("version") != pin.version) return false;
  const JsonValue* got = v.find("files");
  if (got == nullptr || got->items.size() != files.size()) return false;
  for (size_t i = 0; i < files.size(); i += 1) {
    if (got->items[i].str("sha256") != files[i].sha256) return false;
  }
  std::error_code ec;
  // A tester with a live mode isn't whole without it: one installed before it had one is stale, and update builds it.
  if (!pin.live.empty() && !fs::exists(dir / pin.live, ec)) return false;
  return check_of(pin).empty() || fs::exists(dir / check_of(pin), ec);
}

const std::vector<ToolFile>* files_for(const ToolPin& pin, const std::string& platform) {
  auto at = pin.assets.find(platform);
  if (at != pin.assets.end()) return &at->second;
  if (platform.rfind("darwin-", 0) == 0 || platform.rfind("linux-", 0) == 0) {
    at = pin.assets.find("unix");
    if (at != pin.assets.end()) return &at->second;
  }
  return nullptr;
}

std::string where_it_runs(const ToolPin& pin) {
  std::string platforms;
  for (const auto& [platform, files] : pin.assets) platforms += (platforms.empty() ? "" : ", ") + platform;
  std::string out = label_of(pin) + " is pinned for " + (platforms.empty() ? "no machine" : platforms) + ", and this is " + tools_platform();
  if (pin.host == "pc") out += ". It runs on the PC, in WSL distro libdragon: install it there";
  if (pin.host == "pc-windows") out += ". It runs on the PC's Windows side: install it there";
  return out;
}

// The checkout's compiler/testers, for a tester's build step: next to recipes/targets.
std::string testers_dir(const TargetList& list) {
  if (list.folder.empty()) return "";
  std::error_code ec;
  fs::path at = fs::path(list.folder).parent_path().parent_path() / "compiler" / "testers";
  return fs::is_directory(at, ec) ? at.string() : "";
}

// curl, watched: it writes into `file` and this reports how far it's got.
int fetch(const ToolPin& pin, size_t index, const ToolFile& f, const fs::path& file, const fs::path& log, const Pack* pack, const ToolsOut& out) {
  std::error_code ec;
  if (f.url.rfind("pack:", 0) == 0) {
    if (pack == nullptr) return 1;
    fs::copy_file(fs::path(pack->dir) / f.url.substr(5), file, fs::copy_options::overwrite_existing, ec);
    return ec ? 1 : 0;
  }
  std::vector<std::string> words = {"curl", "-fL", "-sS", "--retry", "2", "--connect-timeout", "30", "--speed-limit", "1", "--speed-time", "120", "-o", file.string(), f.url};
  std::vector<char*> argv;
  for (std::string& w : words) argv.push_back(w.data());
  argv.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 2, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  pid_t pid = 0;
  int spawned = posix_spawnp(&pid, "curl", &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  if (spawned != 0) return 127;
  using clock = std::chrono::steady_clock;
  auto last = clock::now();
  long long told = -1;
  int status = 0;
  for (;;) {
    pid_t done = waitpid(pid, &status, WNOHANG);
    long long have = fs::exists(file, ec) ? (long long)fs::file_size(file, ec) : 0;
    bool finished = done == pid;
    // A line every second or every tenth, whichever comes first, and one at the end.
    bool tenth = f.bytes > 0 && (told < 0 || have * 10 / f.bytes > told * 10 / f.bytes);
    if (finished || tenth || clock::now() - last >= std::chrono::seconds(1)) {
      if (have != told) {
        JsonValue v = tool_event("progress", pin);
        v.set("file") = json_number((long long)index);
        v.set("done") = json_number(have);
        v.set("total") = f.bytes >= 0 ? json_number(f.bytes) : JsonValue();
        if (out.json) out.event(v);
        else if (f.bytes > 0) out.say("  " + label_of(pin) + ": " + megabytes(have) + " of " + megabytes(f.bytes) + " (" + std::to_string(have * 100 / f.bytes) + "%)");
        else out.say("  " + label_of(pin) + ": " + megabytes(have));
        told = have;
      }
      last = clock::now();
    }
    if (finished) break;
    usleep(150000);
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int unpack(const ToolFile& f, const fs::path& file, const fs::path& into, std::string& said) {
  std::error_code ec;
  fs::create_directories(into, ec);
  std::string name = f.as.empty() ? fs::path(f.url).filename().string() : f.as;
  int status = 0;
  if (f.unpack == "tar.gz" || f.unpack == "tar.xz" || f.unpack == "tar") {
    std::string z = f.unpack == "tar.gz" ? "z" : f.unpack == "tar.xz" ? "J" : "";
    said = run_shell("tar -x" + z + "f " + shell_quote(file.string()) + " -C " + shell_quote(into.string()) + (f.strip > 0 ? " --strip-components=" + std::to_string(f.strip) : "") + " 2>&1", status);
  } else if (f.unpack == "zip") {
    std::string picks;
    for (const std::string& p : f.pick) picks += " " + shell_quote(p);
    said = run_shell("unzip -q -o " + std::string(f.pick.empty() ? "" : "-j ") + shell_quote(file.string()) + picks + " -d " + shell_quote(into.string()) + " 2>&1", status);
  } else if (f.unpack == "dmg") {
    // A Mac disk image: attached read-only where nobody sees it, each `pick` copied out whole, then detached.
#if defined(__APPLE__)
    if (f.pick.empty()) return said = "a dmg names what to take from it in `pick`", 1;
    fs::path mount = file.string() + ".mnt";
    fs::create_directories(mount, ec);
    said = run_shell("hdiutil attach -nobrowse -readonly -noautoopen -noverify -mountpoint " + shell_quote(mount.string()) + " " + shell_quote(file.string()) + " 2>&1", status);
    if (status != 0) return fs::remove(mount, ec), 1;
    for (const std::string& p : f.pick) {
      if (p.find("..") != std::string::npos || p.empty() || p[0] == '/') {
        said = "`" + p + "` isn't a path inside the image";
        status = 1;
        break;
      }
      said = run_shell("ditto " + shell_quote((mount / p).string()) + " " + shell_quote((into / fs::path(p).filename()).string()) + " 2>&1", status);
      if (status != 0) break;
    }
    int detached = 0;
    run_shell("hdiutil detach -force " + shell_quote(mount.string()) + " >/dev/null 2>&1", detached);
    fs::remove(mount, ec);
#else
    said = "a dmg unpacks only on a Mac";
    return 1;
#endif
  } else if (f.unpack == "file" || f.unpack == "appimage" || f.unpack.empty()) {
    fs::copy_file(file, into / name, fs::copy_options::overwrite_existing, ec);
    if (ec) return said = ec.message(), 1;
    fs::permissions(into / name, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
    if (f.unpack == "appimage") said = run_shell("cd " + shell_quote(into.string()) + " && ./" + shell_quote(name) + " --appimage-extract >/dev/null 2>&1", status);
  } else {
    said = "no way to unpack `" + f.unpack + "`";
    return 1;
  }
  return status;
}

// One tool, from nothing to whole. Everything happens in its own folder under .partial, which moves into place last.
int install_one(const TargetProfile& t, const TargetList& list, const ToolPin& pin, const ToolsOut& out) {
  fs::path root = tools_folder();
  if (root.empty()) return out.event(failure(&pin, "folder", "no tools folder: set KEEL_TOOLS_DIR or HOME")), kToolsFailed;
  if (!safe_word(pin.id) || !safe_word(pin.version)) return out.event(failure(&pin, "pin", "a tool's id and version must be plain words")), kToolsFailed;
  for (const std::string& need : pin.needs) {
    if (!has_command(need)) {
      out.event(failure(&pin, "needs", label_of(pin) + " builds here and needs `" + need + "`, which isn't on this machine"));
      return kToolsFailed;
    }
  }
  std::error_code ec;
  fs::create_directories(root / ".partial", ec);
  fs::create_directories(root / ".locks", ec);
  std::string key = pin.id + "-" + pin.version;
  // One install of a tool at a time, across processes. The lock goes when this process does, however it ends.
  int lock = ::open((root / ".locks" / (key + ".lock")).c_str(), O_CREAT | O_RDWR, 0644);
  if (lock < 0) return out.event(failure(&pin, "folder", "can't write in " + root.string())), kToolsFailed;
  if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
    out.say("  " + label_of(pin) + ": another install of it is running, waiting");
    flock(lock, LOCK_EX);
  }
  struct Unlock { int fd; ~Unlock() { ::close(fd); } } unlock{lock};
  ToolState st = pin_state(pin, t, list);
  if (st.state == "installed") {
    JsonValue v = tool_event("skip", pin);
    v.set("state") = json_text("installed");
    v.set("dir") = json_text(st.dir);
    out.json ? out.event(v) : out.say("  " + label_of(pin) + ": installed while this waited");
    return kToolsOk;
  }
  // Whatever an earlier, interrupted install left is no use: nobody else holds this tool's lock.
  for (const auto& entry : fs::directory_iterator(root / ".partial", ec)) {
    if (entry.path().filename().string().rfind(key + ".", 0) == 0) fs::remove_all(entry.path(), ec);
  }
  fs::path stage = root / ".partial" / (key + "." + std::to_string(getpid()));
  fs::create_directories(stage, ec);
  auto give_up = [&](const std::string& kind, const std::string& message) {
    std::error_code ignore;
    fs::remove_all(stage, ignore);
    for (size_t i = 0; i < st.files.size(); i += 1) fs::remove(stage.string() + ".dl" + std::to_string(i), ignore);
    fs::remove(stage.string() + ".log", ignore);
    out.event(failure(&pin, kind, message));
    return kToolsFailed;
  };
  const Pack* pack = list.pack_of(t);
  for (size_t i = 0; i < st.files.size(); i += 1) {
    const ToolFile& f = st.files[i];
    if (!url_allowed(f.url)) return give_up("url", f.url + " isn't an https release URL");
    fs::path file = stage.string() + ".dl" + std::to_string(i);
    JsonValue v = tool_event("download", pin);
    v.set("file") = json_number((long long)i);
    v.set("url") = json_text(f.url);
    v.set("total") = f.bytes >= 0 ? json_number(f.bytes) : JsonValue();
    out.json ? out.event(v) : out.say("  " + label_of(pin) + ": fetching " + f.url + " (" + megabytes(f.bytes) + ")");
    int got = fetch(pin, i, f, file, stage.string() + ".log", pack, out);
    if (got != 0) {
      std::string said = read_file(stage.string() + ".log");
      return give_up("download", label_of(pin) + " didn't download from " + f.url + (said.empty() ? "" : ": " + said.substr(0, 400)));
    }
    std::string sum = file_sha256(file);
    JsonValue check = tool_event("verify", pin);
    check.set("file") = json_number((long long)i);
    check.set("sha256") = json_text(f.sha256);
    check.set("ok").kind = JsonValue::Bool;
    check.set("ok").yes = sum == f.sha256;
    if (sum != f.sha256) {
      check.set("got") = json_text(sum);
      if (out.json) out.event(check);
      return give_up("sha256", label_of(pin) + ": " + f.url + " has sha256 " + sum + ", and the pin is " + f.sha256 + ". Nothing was unpacked");
    }
    out.json ? out.event(check) : out.say("  " + label_of(pin) + ": sha256 matches the pin");
    JsonValue u = tool_event("unpack", pin);
    u.set("file") = json_number((long long)i);
    if (out.json) out.event(u);
    std::string said;
    if (unpack(f, file, stage / f.into, said) != 0) return give_up("unpack", label_of(pin) + " didn't unpack: " + said.substr(0, 400));
    fs::remove(file, ec);
  }
  if (!pin.build.empty()) {
    out.json ? out.event(tool_event("build", pin)) : out.say("  " + label_of(pin) + ": building");
    std::string env = "MOLTEN_TESTERS=" + shell_quote(testers_dir(list)) + " TOOL_DIR=" + shell_quote(stage.string()) + " ";
    int status = 0;
    run_shell("cd " + shell_quote(stage.string()) + " && " + env + "sh -c " + shell_quote(pin.build) + " > .build.log 2>&1", status);
    if (status != 0) {
      std::string said = read_file((stage / ".build.log").string());
      return give_up("build", label_of(pin) + " didn't build: " + said.substr(said.size() > 1500 ? said.size() - 1500 : 0));
    }
  }
  if (!check_of(pin).empty() && !fs::exists(stage / check_of(pin), ec)) return give_up("unpack", label_of(pin) + " has no " + check_of(pin) + " after it unpacked");
  if (!pin.live.empty() && !fs::exists(stage / pin.live, ec)) return give_up("build", label_of(pin) + " has no " + pin.live + ", its live mode, after it built");
  JsonValue marker;
  marker.set("format") = json_text("keel-tool@1");
  marker.set("id") = json_text(pin.id);
  marker.set("version") = json_text(pin.version);
  marker.set("role") = json_text(pin.role);
  marker.set("name") = json_text(pin.name);
  marker.set("platform") = json_text(tools_platform());
  JsonValue& files = marker.set("files");
  files.kind = JsonValue::Arr;
  for (const ToolFile& f : st.files) {
    JsonValue one;
    one.set("url") = json_text(f.url);
    one.set("sha256") = json_text(f.sha256);
    files.items.push_back(one);
  }
  std::ofstream(stage / kMarker) << write_json(marker, true) << "\n";
  fs::path final_dir = root / pin.id / pin.version;
  fs::create_directories(final_dir.parent_path(), ec);
  if (fs::exists(final_dir, ec)) {
    fs::path old = root / ".partial" / (key + ".old." + std::to_string(getpid()));
    fs::rename(final_dir, old, ec);
    fs::remove_all(old, ec);
  }
  fs::rename(stage, final_dir, ec);
  if (ec) return give_up("folder", "couldn't move " + label_of(pin) + " into " + final_dir.string() + ": " + ec.message());
  fs::remove(stage.string() + ".log", ec);
  JsonValue done = tool_event("installed", pin);
  done.set("dir") = json_text(final_dir.string());
  out.json ? out.event(done) : out.say("  " + label_of(pin) + ": installed in " + final_dir.string());
  return kToolsOk;
}

// No role is what a build and the replay gate need: the toolchain and the tester. A player installs only when it's asked for.
bool wanted(const ToolPin& pin, const std::string& role) { return role.empty() ? pin.role != "player" : pin.role == role; }

JsonValue state_json(const ToolPin& pin, const ToolState& st) {
  JsonValue v;
  v.set("id") = json_text(pin.id);
  v.set("name") = json_text(pin.name);
  v.set("role") = json_text(pin.role);
  v.set("version") = json_text(pin.version);
  v.set("state") = json_text(st.state);
  v.set("bytes") = st.size_known ? json_number(st.bytes) : JsonValue();
  if (!st.dir.empty()) v.set("dir") = json_text(st.dir);
  // What to launch: for a player, the program itself, which for a Mac app is the binary inside its bundle.
  if (pin.role == "player" && st.state == "installed" && !check_of(pin).empty()) v.set("exe") = json_text((fs::path(st.dir) / check_of(pin)).string());
  // And a tester's live mode, which plays in the editor's viewport.
  if (pin.role == "tester" && st.state == "installed" && !pin.live.empty()) v.set("live") = json_text((fs::path(st.dir) / pin.live).string());
  if (!st.why.empty()) v.set("why") = json_text(st.why);
  return v;
}

// Owner files stop a tester before anything for it is fetched. The message names the file and the folder, never what's in it.
int ask_for_files(const TargetProfile& t, const ToolsOut& out) {
  std::vector<std::string> missing = missing_tester_files(t);
  if (missing.empty()) return kToolsOk;
  for (const std::string& file : missing) {
    JsonValue v;
    v.set("event") = json_text("needs-file");
    v.set("target") = json_text(t.id);
    v.set("file") = json_text(file);
    v.set("folder") = json_text(testers_folder().string());
    v.set("message") = json_text(t.label + "'s tester needs " + file + ", which only you can supply, from your own console. Put it at " + (testers_folder() / file).string() +
                                 ". KEEL never downloads it, and it stays on this machine");
    out.json ? out.event(v) : out.say(v.str("message") + ".");
  }
  return kToolsNeedsFile;
}

const TargetProfile* target_named(const Args& a, const TargetList& list, const std::string& name, int& code) {
  const TargetProfile* t = list.find(name);
  if (t == nullptr) code = tool_error(Code::MOL0604, "molten tools", "no target is named " + name + ": see `molten targets`", a.json);
  return t;
}

void done_event(const ToolsOut& out, int code) {
  JsonValue v;
  v.set("event") = json_text("done");
  v.set("ok").kind = JsonValue::Bool;
  v.set("ok").yes = code == kToolsOk;
  v.set("code") = json_number(code);
  if (out.json) out.event(v);
}

// Every whole install in the folder, by its marker.
std::vector<std::pair<std::string, std::string>> installed_tools() {
  std::vector<std::pair<std::string, std::string>> out;
  std::error_code ec;
  fs::path root = tools_folder();
  for (const auto& id : fs::directory_iterator(root, ec)) {
    if (!id.is_directory() || id.path().filename().string().rfind(".", 0) == 0) continue;
    for (const auto& version : fs::directory_iterator(id.path(), ec)) {
      if (fs::exists(version.path() / kMarker, ec)) out.emplace_back(id.path().filename().string(), version.path().filename().string());
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

void remove_tool(const std::string& id, const std::string& version, const ToolsOut& out, const std::string& note) {
  std::error_code ec;
  fs::path dir = tools_folder() / id / version;
  fs::remove_all(dir, ec);
  if (fs::is_empty(dir.parent_path(), ec)) fs::remove(dir.parent_path(), ec);
  JsonValue v;
  v.set("event") = json_text("removed");
  v.set("tool") = json_text(id);
  v.set("version") = json_text(version);
  v.set("dir") = json_text(dir.string());
  out.json ? out.event(v) : out.say("removed " + id + " " + version + " from " + dir.string() + note);
}

std::vector<std::string> users_of(const TargetList& list, const std::string& id, const std::string& version) {
  std::vector<std::string> out;
  for (const TargetProfile& t : list.targets) {
    for (const ToolPin& p : t.tools) {
      if (p.id == id && p.version == version) out.push_back(t.id);
    }
  }
  return out;
}

// The tester that plays live here, or null and why not: no tester pinned for this machine, or one with no live mode yet.
const ToolPin* viewport_tester(const TargetProfile& t, const TargetList& list, std::string& why) {
  const ToolPin* tester = nullptr;
  for (const ToolPin& p : t.tools) {
    if (tester == nullptr && p.role == "tester") tester = &p;
  }
  if (tester == nullptr) {
    why = "no tester pin for this platform: " + t.label + " pins none";
    return nullptr;
  }
  ToolState st = pin_state(*tester, t, list);
  if (st.state == "locked") {
    why = st.why;
    return nullptr;
  }
  if (st.state != "installed" && st.state != "missing" && st.state != "stale") {
    why = "no tester pin for this platform: " + st.why;
    return nullptr;
  }
  if (tester->live.empty()) {
    why = "the tester has no live mode yet: " + label_of(*tester) + " plays only for the gate, so " + t.label + " plays in its player's window";
    return nullptr;
  }
  return tester;
}

}  // namespace

fs::path tools_folder() {
  if (const char* dir = std::getenv("KEEL_TOOLS_DIR"); dir != nullptr && *dir != 0) return fs::absolute(dir);
  const char* home = std::getenv("HOME");
  return home == nullptr || *home == 0 ? fs::path() : fs::path(home) / ".keel" / "tools";
}

std::string tools_platform() {
#if defined(__APPLE__)
  std::string os = "darwin";
#elif defined(__linux__)
  std::string os = "linux";
#else
  std::string os = "other";
#endif
#if defined(__aarch64__) || defined(__arm64__)
  return os + "-arm64";
#elif defined(__x86_64__)
  return os + "-x64";
#else
  return os + "-other";
#endif
}

void ToolsOut::event(const JsonValue& v) const {
  if (json) {
    std::fputs((write_json(v) + "\n").c_str(), to);
  } else if (v.str("event") == "error") {
    std::fputs(("  " + v.str("message") + "\n").c_str(), to);
  }
  std::fflush(to);
}

void ToolsOut::say(const std::string& line) const {
  if (json) return;
  std::fputs((line + "\n").c_str(), to);
  std::fflush(to);
}

ToolState pin_state(const ToolPin& pin, const TargetProfile& t, const TargetList& list) {
  ToolState st;
  if (target_locked(t, list)) {
    st.state = "locked";
    st.why = t.label + " is licensed: its pack `" + t.pack + "` isn't here. Set KEEL_TARGET_PACKS or KEEL_PRIVATE_DIR to where it is";
    return st;
  }
  if (!pin.env.empty()) {
    if (const char* own = std::getenv(pin.env.c_str()); own != nullptr && *own != 0) {
      st.state = "own";
      st.dir = own;
      st.why = pin.env + " is set, so that " + pin.name + " is used and nothing installs";
      return st;
    }
  }
  const std::vector<ToolFile>* files = files_for(pin, tools_platform());
  if (files == nullptr && !pin.gap.empty()) {
    st.state = "unpinned";
    st.why = pin.gap;
    return st;
  }
  if (files == nullptr) {
    st.state = "elsewhere";
    st.why = where_it_runs(pin);
    return st;
  }
  st.files = *files;
  for (const ToolFile& f : st.files) {
    if (f.sha256.size() != 64 || f.url.empty()) {
      st.state = "unpinned";
      st.why = pin.gap.empty() ? f.url + " has no sha256 pinned, so it doesn't install" : pin.gap;
      return st;
    }
    if (f.bytes < 0) st.size_known = false;
    else st.bytes += f.bytes;
  }
  fs::path dir = tools_folder() / pin.id / pin.version;
  std::error_code ec;
  if (!tools_folder().empty() && marker_matches(dir, pin, st.files)) {
    st.state = "installed";
    st.dir = dir.string();
  } else if (!tools_folder().empty() && fs::exists(dir, ec)) {
    st.state = "stale";
    st.why = dir.string() + " isn't what the profile pins now: `molten tools update " + t.id + "` replaces it";
  } else {
    st.state = "missing";
  }
  return st;
}

std::string installed_tool_dir(const TargetProfile& t, const std::string& role) {
  for (const ToolPin& pin : t.tools) {
    if (pin.role != role) continue;
    ToolState st = pin_state(pin, t, target_list());
    if (st.state == "installed") return st.dir;
  }
  return "";
}

int ensure_tools(const TargetProfile& t, const TargetList& list, const std::string& role, const ToolsOut& out) {
  if (target_locked(t, list)) {
    out.event(failure(nullptr, "locked", t.label + " is licensed, and its tools install only with its pack. Pack `" + t.pack +
                                              "` isn't here: set KEEL_TARGET_PACKS or KEEL_PRIVATE_DIR to where it is"));
    return kToolsLocked;
  }
  int code = kToolsOk;
  bool stop_tester = false;
  // Only a tester that runs on this machine reads this machine's tester folder. One on the PC has its own files there.
  bool tester_here = false;
  for (const ToolPin& pin : t.tools) {
    std::string state = pin.role == "tester" ? pin_state(pin, t, list).state : "";
    tester_here = tester_here || state == "missing" || state == "stale" || state == "installed" || state == "own";
  }
  if ((role.empty() || role == "tester") && !t.tester_files.empty() && tester_here) {
    code = ask_for_files(t, out);
    stop_tester = code != kToolsOk;
  }
  JsonValue plan;
  plan.set("event") = json_text("plan");
  plan.set("stream") = json_text("keel-tools@1");
  plan.set("target") = json_text(t.id);
  plan.set("platform") = json_text(tools_platform());
  plan.set("folder") = json_text(tools_folder().string());
  JsonValue& tools = plan.set("tools");
  tools.kind = JsonValue::Arr;
  long long bytes = 0;
  bool known = true;
  std::vector<std::pair<const ToolPin*, ToolState>> todo;
  for (const ToolPin& pin : t.tools) {
    if (!wanted(pin, role)) continue;
    ToolState st = pin_state(pin, t, list);
    if (stop_tester && pin.role == "tester" && (st.state == "missing" || st.state == "stale")) {
      st.state = "waiting";
      st.why = "it waits for the owner's file";
    }
    if (st.state == "missing" || st.state == "stale") {
      bytes += st.size_known ? st.bytes : 0;
      known = known && st.size_known;
    }
    tools.items.push_back(state_json(pin, st));
    todo.emplace_back(&pin, st);
  }
  plan.set("bytes") = json_number(bytes);
  plan.set("sizeKnown").kind = JsonValue::Bool;
  plan.set("sizeKnown").yes = known;
  if (out.json) out.event(plan);
  for (auto& [pin, st] : todo) {
    if (st.state == "missing" || st.state == "stale") {
      out.say(t.id + " needs " + label_of(*pin) + " (its " + pin->role + ", " + megabytes(st.size_known ? st.bytes : -1) + "): installing into " +
              (tools_folder() / pin->id / pin->version).string());
      code = worse(code, install_one(t, list, *pin, out));
      continue;
    }
    JsonValue v = tool_event("skip", *pin);
    v.set("state") = json_text(st.state);
    if (!st.why.empty()) v.set("why") = json_text(st.why);
    if (!st.dir.empty()) v.set("dir") = json_text(st.dir);
    if (out.json) out.event(v);
    if (st.state == "elsewhere" || st.state == "unpinned") {
      out.say(t.id + ": " + st.why + ".");
      code = worse(code, kToolsElsewhere);
    }
  }
  return code;
}

void tools_json(const TargetProfile& t, const TargetList& list, JsonValue& v) {
  JsonValue& tools = v.set("tools");
  tools.kind = JsonValue::Arr;
  long long bytes = 0;
  bool known = true, any_here = false, all_here = true, tester_ok = true, tester_pinned = false;
  for (const ToolPin& pin : t.tools) {
    ToolState st = pin_state(pin, t, list);
    tools.items.push_back(state_json(pin, st));
    // A player is listed, and never counts: `installed` and the download are what a build and the gate need.
    if (pin.role == "player") continue;
    bool here = st.state == "installed" || st.state == "own" || st.state == "missing" || st.state == "stale";
    any_here = any_here || here;
    if (st.state == "missing" || st.state == "stale") {
      all_here = false;
      bytes += st.size_known ? st.bytes : 0;
      known = known && st.size_known;
    }
    if (pin.role == "tester") {
      tester_pinned = true;
      if (st.state == "missing" || st.state == "stale" || st.state == "locked") tester_ok = false;
    }
  }
  v.set("installed") = JsonValue();  // null: nothing pinned can install on this machine.
  if (any_here) {
    v.set("installed").kind = JsonValue::Bool;
    v.set("installed").yes = all_here;
  }
  v.set("downloadBytes") = json_number(bytes);
  v.set("downloadSizeKnown").kind = JsonValue::Bool;
  v.set("downloadSizeKnown").yes = known;
  if (!t.tester_files.empty() || tester_pinned) {
    v.set("testerReady").kind = JsonValue::Bool;
    v.set("testerReady").yes = tester_ok && tester_ready(t);
  }
  // Play in the viewport: the target's own tester, live, on this machine. `molten play T ROM --frames FILE` installs it.
  std::string why;
  const ToolPin* tester = viewport_tester(t, list, why);
  v.set("viewport").kind = JsonValue::Bool;
  v.set("viewport").yes = tester != nullptr;
  if (tester == nullptr) v.set("viewportWhy") = json_text(why);
}

int run_tools(const Args& a) {
  const TargetList& list = target_list();
  if (list.folder.empty()) return tool_error(Code::MOL0603, "recipes/targets", "no target profiles found: set KEEL_TARGETS_DIR", a.json);
  if (!list.problem.empty()) return tool_error(Code::MOL0603, list.problem, "a target file wouldn't read", a.json);
  const char* const form = "molten tools install|list|remove|update [TARGET] [--role toolchain|tester|player] [--json]";
  if (a.plain.empty() || !a.bad.empty()) return usage(form, a.json);
  const std::string verb = a.plain[0];
  const std::string name = a.plain.size() > 1 ? a.plain[1] : "";
  const std::string role = a.opt("role");
  if (a.plain.size() > 2 || (verb != "install" && verb != "list" && verb != "remove" && verb != "update")) return usage(form, a.json);
  if (!role.empty() && role != "toolchain" && role != "tester" && role != "player") return usage("--role is toolchain, tester or player", a.json);
  if (!role.empty() && verb != "install") return usage("--role goes with `molten tools install TARGET`", a.json);
  ToolsOut out;
  out.json = a.json;
  int code = 0;
  const TargetProfile* t = nullptr;
  if (!name.empty() && (t = target_named(a, list, name, code)) == nullptr) return code;

  if (verb == "install") {
    if (t == nullptr) return usage("molten tools install TARGET: name the target whose tools to install", a.json);
    code = ensure_tools(*t, list, role, out);
    done_event(out, code);
    return code;
  }

  if (verb == "list") {
    JsonValue v;
    v.set("folder") = json_text(tools_folder().string());
    v.set("platform") = json_text(tools_platform());
    JsonValue& tools = v.set("tools");
    tools.kind = JsonValue::Arr;
    if (t != nullptr) {
      v.set("target") = json_text(t->id);
      for (const ToolPin& pin : t->tools) tools.items.push_back(state_json(pin, pin_state(pin, *t, list)));
    } else {
      for (const auto& [id, version] : installed_tools()) {
        JsonValue one;
        one.set("id") = json_text(id);
        one.set("version") = json_text(version);
        one.set("dir") = json_text((tools_folder() / id / version).string());
        JsonValue& users = one.set("usedBy");
        users.kind = JsonValue::Arr;
        for (const std::string& u : users_of(list, id, version)) users.items.push_back(json_text(u));
        tools.items.push_back(one);
      }
    }
    if (a.json) {
      std::puts(write_json(v).c_str());
      return 0;
    }
    std::printf("tools folder: %s (%s)\n", v.str("folder").c_str(), tools_platform().c_str());
    if (tools.items.empty()) std::puts(t != nullptr ? "  this target pins no tools" : "  nothing installed");
    for (const JsonValue& one : tools.items) {
      std::string users;
      if (const JsonValue* u = one.find("usedBy")) {
        for (const JsonValue& x : u->items) users += (users.empty() ? "" : ", ") + x.text;
      }
      std::string state = one.str("state").empty() ? "installed" : one.str("state");
      std::string size = one.find("bytes") != nullptr && one.find("bytes")->kind == JsonValue::Num ? ", " + megabytes(one.find("bytes")->whole()) : "";
      std::printf("  %-16s %-10s %-10s %s%s\n", one.str("id").c_str(), one.str("version").c_str(), state.c_str(),
                  one.str("why").empty() ? (users.empty() ? one.str("dir").c_str() : ("for " + users).c_str()) : one.str("why").c_str(), state == "missing" ? size.c_str() : "");
    }
    return 0;
  }

  if (verb == "remove") {
    if (t != nullptr) {
      for (const ToolPin& pin : t->tools) {
        std::error_code ec;
        if (!safe_word(pin.id) || !safe_word(pin.version) || !fs::exists(tools_folder() / pin.id / pin.version / kMarker, ec)) continue;
        std::string also;
        for (const std::string& u : users_of(list, pin.id, pin.version)) {
          if (u != t->id) also += (also.empty() ? "" : ", ") + u;
        }
        remove_tool(pin.id, pin.version, out, also.empty() ? "" : " (also used by " + also + ")");
      }
    } else {
      for (const auto& [id, version] : installed_tools()) remove_tool(id, version, out, "");
      std::error_code ec;
      fs::remove_all(tools_folder() / ".partial", ec);
    }
    done_event(out, 0);
    return 0;
  }

  // update: what's installed moves to what the profiles pin now, and versions no profile pins any more go.
  std::set<std::string> have_ids;
  for (const auto& [id, version] : installed_tools()) have_ids.insert(id);
  std::set<std::string> done;
  for (const TargetProfile& one : list.targets) {
    if (t != nullptr && one.id != t->id) continue;
    for (const ToolPin& pin : one.tools) {
      std::string key = pin.id + "@" + pin.version;
      // With no target, only what's installed moves. A player moves only once someone has installed one.
      if (done.count(key) != 0 || ((t == nullptr || pin.role == "player") && have_ids.count(pin.id) == 0)) continue;
      ToolState st = pin_state(pin, one, list);
      if (st.state != "missing" && st.state != "stale") continue;
      done.insert(key);
      out.say(one.id + ": " + label_of(pin) + " is what its profile pins now");
      code = worse(code, install_one(one, list, pin, out));
    }
  }
  for (const auto& [id, version] : installed_tools()) {
    if (t != nullptr) {
      bool mine = false;
      for (const ToolPin& pin : t->tools) mine = mine || pin.id == id;
      if (!mine) continue;
    }
    if (users_of(list, id, version).empty()) remove_tool(id, version, out, ": no profile pins it now");
  }
  done_event(out, code);
  return code;
}

namespace {

// What the build beside a ROM was seeded with: a cut's game.c starts `#define MOLTEN_SEED 7UL`.
std::string seed_beside(const std::string& rom) {
  std::ifstream in(fs::path(rom).parent_path() / "game.c");
  std::string line;
  if (!std::getline(in, line) || line.rfind("#define MOLTEN_SEED ", 0) != 0) return "";
  std::string seed = line.substr(20);
  while (!seed.empty() && !std::isdigit(static_cast<unsigned char>(seed.back()))) seed.pop_back();
  return seed;
}

// `molten play T ROM --frames FILE`: the target's tester, live, drawing into FILE for the editor's viewport and taking
// its keys and tape lines on stdin. It's installed first if it isn't. A live program takes
//   LIVE --frames FILE --target T --sha256 HEX [--seed N] [--molten MOLTEN --entry ENTRY] ROM
// and with --entry, `d` digests the tape so far through this molten, and a tape it saves names the entry.
int play_live(const Args& a, const TargetProfile& t, const TargetList& list, const std::string& rom) {
  std::string why;
  const ToolPin* pin = viewport_tester(t, list, why);
  if (pin == nullptr) return tool_error(Code::MOL0601, t.source, t.label + " can't play in the viewport here: " + why, a.json);
  ToolState st = pin_state(*pin, t, list);
  if (st.state == "missing" || st.state == "stale") {
    ToolsOut out;
    out.json = a.json;
    out.to = stderr;
    if (ensure_tools(t, list, "tester", out) == kToolsFailed) return tool_error(Code::MOL0601, t.source, label_of(*pin) + " didn't install: see above", a.json);
    st = pin_state(*pin, t, list);
  }
  if (st.state != "installed") return tool_error(Code::MOL0601, t.source, st.why.empty() ? label_of(*pin) + " isn't installed" : st.why, a.json);
  std::error_code ec;
  const std::string exe = (fs::path(st.dir) / pin->live).string();
  const std::string frames = fs::absolute(a.opt("frames"), ec).string();
  std::vector<std::string> words = {exe, "--frames", frames, "--target", t.id, "--sha256", file_sha256(rom)};
  if (std::string seed = seed_beside(rom); !seed.empty()) words.insert(words.end(), {"--seed", seed});
  if (!a.opt("entry").empty()) {
    const std::string entry = fs::absolute(a.opt("entry"), ec).string();
    if (!fs::is_regular_file(entry, ec)) return tool_error(Code::MOL0603, a.opt("entry"), "no entry is at " + a.opt("entry"), a.json);
    words.insert(words.end(), {"--molten", exe_path(), "--entry", entry});
  }
  words.push_back(rom);
  if (a.json) {
    JsonValue v;
    v.set("event") = json_text("play");
    v.set("target") = json_text(t.id);
    v.set("tool") = json_text(pin->id);
    v.set("version") = json_text(pin->version);
    v.set("exe") = json_text(exe);
    v.set("rom") = json_text(rom);
    v.set("frames") = json_text(frames);
    std::fputs((write_json(v) + "\n").c_str(), stderr);
  } else {
    std::fprintf(stderr, "playing %s in %s, live, for the viewport\n", rom.c_str(), label_of(*pin).c_str());
  }
  std::fflush(stdout);
  std::fflush(stderr);
  // As with the player, the tester takes this process over: the editor's pipes and its stop reach it directly.
  std::vector<char*> argv;
  for (std::string& w : words) argv.push_back(w.data());
  argv.push_back(nullptr);
  execv(exe.c_str(), argv.data());
  return tool_error(Code::MOL0601, exe, label_of(*pin) + " wouldn't start: " + std::strerror(errno), a.json);
}

}  // namespace

int run_play(const Args& a) {
  const TargetList& list = target_list();
  if (list.folder.empty()) return tool_error(Code::MOL0603, "recipes/targets", "no target profiles found: set KEEL_TARGETS_DIR", a.json);
  if (!list.problem.empty()) return tool_error(Code::MOL0603, list.problem, "a target file wouldn't read", a.json);
  if (a.plain.size() != 2 || !a.bad.empty()) return usage("molten play TARGET ROM [--frames FILE [--entry ENTRY]] [--json]", a.json);
  int code = 0;
  const TargetProfile* t = target_named(a, list, a.plain[0], code);
  if (t == nullptr) return code;
  std::error_code ec;
  const std::string rom = fs::absolute(a.plain[1], ec).string();
  if (!fs::is_regular_file(rom, ec)) return tool_error(Code::MOL0603, a.plain[1], "no ROM is at " + a.plain[1] + ": build it first", a.json);
  if (!a.opt("frames").empty()) return play_live(a, *t, list, rom);
  if (!a.opt("entry").empty()) return usage("--entry goes with --frames: it's the game a viewport tape replays", a.json);
  const ToolPin* pin = nullptr;
  for (const ToolPin& p : t->tools) {
    if (pin == nullptr && p.role == "player") pin = &p;
  }
  if (pin == nullptr) return tool_error(Code::MOL0601, t->source, t->label + " pins no player yet", a.json);
  ToolState st = pin_state(*pin, *t, list);
  if (st.state == "missing" || st.state == "stale") {
    // Installed on first use, as a build's toolchain is, with progress on stderr.
    ToolsOut out;
    out.json = a.json;
    out.to = stderr;
    if (ensure_tools(*t, list, "player", out) == kToolsFailed) return tool_error(Code::MOL0601, t->source, label_of(*pin) + " didn't install: see above", a.json);
    st = pin_state(*pin, *t, list);
  }
  if (st.state != "installed") return tool_error(Code::MOL0601, t->source, st.why.empty() ? label_of(*pin) + " isn't installed" : st.why, a.json);
  const std::string exe = (fs::path(st.dir) / check_of(*pin)).string();
  if (a.json) {
    JsonValue v;
    v.set("event") = json_text("play");
    v.set("target") = json_text(t->id);
    v.set("tool") = json_text(pin->id);
    v.set("version") = json_text(pin->version);
    v.set("exe") = json_text(exe);
    v.set("rom") = json_text(rom);
    std::fputs((write_json(v) + "\n").c_str(), stderr);
  } else {
    std::fprintf(stderr, "playing %s in %s\n", rom.c_str(), label_of(*pin).c_str());
  }
  std::fflush(stdout);
  std::fflush(stderr);
  // The player takes this process over, rather than `open -a`, which hands the app to the system: whoever started molten
  // holds the player itself, so stopping this process stops the game.
  std::vector<std::string> words = {exe, rom};
  std::vector<char*> argv;
  for (std::string& w : words) argv.push_back(w.data());
  argv.push_back(nullptr);
  execv(exe.c_str(), argv.data());
  return tool_error(Code::MOL0601, exe, label_of(*pin) + " wouldn't start: " + std::strerror(errno), a.json);
}

}  // namespace molten
