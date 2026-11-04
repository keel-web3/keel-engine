#include "activity.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "json.hpp"
#include "json_read.hpp"
#include "target_tools.hpp"
#include "tools.hpp"

namespace molten {

Args parse_args(int argc, char** argv);  // main.cpp

namespace fs = std::filesystem;

namespace {

const char* const kSchema = "keel-activity@1";
const size_t kLineMax = 4096;                 // Linux's PIPE_BUF, newline included: a note's 500 characters fit.
const size_t kTextMax = 200;                  // Bytes of a line's `text`, cut on a character.
const size_t kNoteMax = 500;                  // Characters of a note's.
const uintmax_t kDayMax = 16u * 1024 * 1024;  // A day's file takes no more lines past this.
const char* const kKinds[] = {"start", "step", "edit", "run", "result", "done", "blocked"};  // post's; `note` has its own command

std::vector<std::string> g_touched;

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v == nullptr ? "" : v;
}

// At most `max` bytes, never ending inside a UTF-8 character.
std::string cut(std::string s, size_t max) {
  if (s.size() <= max) return s;
  size_t n = max;
  while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n -= 1;
  return s.substr(0, n);
}

// At most `max` characters.
std::string cut_chars(const std::string& s, size_t max) {
  size_t chars = 0;
  for (size_t i = 0; i < s.size(); i += 1) {
    if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
    if (chars == max) return s.substr(0, i);
    chars += 1;
  }
  return s;
}

bool token_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '+' || c == '='; }

// Text an agent or a hook gives: one line, short, and nothing that looks like a key or a token. The hook does the same.
std::string clean_text(const std::string& given, bool note = false) {
  std::string s = cut(given, 4000);
  for (char& c : s) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
  }
  static const std::regex named("([A-Za-z0-9_]*(?:api[_-]?key|token|secret|passw(?:or)?d|pwd|private[_-]?key))(\\s*[:=]\\s*)(\"[^\"]*\"|'[^']*'|\\S+)", std::regex::icase);
  static const std::regex bearer("(bearer\\s+)\\S+", std::regex::icase);
  static const std::regex shaped("(?:sk|pk|rk)[-_][A-Za-z0-9_-]{12,}|gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|AKIA[0-9A-Z]{16}|xox[abposr]-[A-Za-z0-9-]{10,}|-----BEGIN[A-Z ]*PRIVATE KEY-----");
  s = std::regex_replace(s, named, "$1$2[redacted]");
  s = std::regex_replace(s, bearer, "$1[redacted]");
  s = std::regex_replace(s, shaped, "[redacted]");
  // A long run of letters and digits together, such as a hex key or a base64 token.
  std::string out;
  for (size_t i = 0; i < s.size();) {
    if (!token_char(s[i])) {
      out += s[i++];
      continue;
    }
    size_t j = i;
    bool digit = false, letter = false;
    for (; j < s.size() && token_char(s[j]); j += 1) {
      digit = digit || std::isdigit(static_cast<unsigned char>(s[j]));
      letter = letter || std::isalpha(static_cast<unsigned char>(s[j]));
    }
    out += j - i >= 32 && digit && letter ? std::string("[redacted]") : s.substr(i, j - i);
    i = j;
  }
  size_t a = out.find_first_not_of(' ');
  size_t b = out.find_last_not_of(' ');
  if (a == std::string::npos) return "";
  return note ? cut_chars(out.substr(a, b - a + 1), kNoteMax) : cut(out.substr(a, b - a + 1), kTextMax);
}

std::string clean_word(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
  }
  return cut(out, 64);
}

struct Agent {
  std::string id, name, provider, parent;
};

// KEEL_AGENT_ID, KEEL_AGENT_NAME, KEEL_AGENT_PROVIDER and KEEL_AGENT_PARENT, else the Claude Code session this runs in,
// else a person at a terminal. Codex is told by its sandbox's variables, and Claude Code by CLAUDECODE.
Agent agent_from_env() {
  Agent a;
  a.id = clean_word(env("KEEL_AGENT_ID"));
  bool claude = !env("CLAUDECODE").empty() || !env("CLAUDE_CODE_SESSION_ID").empty();
  bool from_session = false;
  for (const char* name : {"CLAUDE_CODE_SESSION_ID", "CLAUDE_SESSION_ID"}) {
    if (a.id.empty() && !env(name).empty()) {
      a.id = clean_word(env(name));
      from_session = true;
    }
  }
  bool codex = !env("CODEX_SANDBOX").empty() || !env("CODEX_SANDBOX_NETWORK_DISABLED").empty();
  a.provider = clean_word(env("KEEL_AGENT_PROVIDER"));
  if (a.provider.empty()) a.provider = claude ? "claude-code" : codex ? "codex" : !a.id.empty() ? "agent" : "person";
  if (a.id.empty()) a.id = "person";
  a.name = clean_word(env("KEEL_AGENT_NAME"));
  if (a.name.empty()) a.name = from_session ? "claude-" + a.id.substr(0, 8) : a.id;
  a.parent = clean_word(env("KEEL_AGENT_PARENT"));
  return a;
}

fs::path real(const fs::path& p) {
  std::error_code ec;
  fs::path out = fs::weakly_canonical(fs::absolute(p, ec), ec);
  return ec ? fs::absolute(p, ec).lexically_normal() : out;
}

// The project a path is in: the nearest folder above it holding molten.json, else the top of its repository, else
// the folder itself.
fs::path project_of(const fs::path& path) {
  std::error_code ec;
  fs::path start = real(path);
  if (!fs::is_directory(start, ec)) start = start.parent_path();
  for (fs::path p = start;; p = p.parent_path()) {
    if (fs::exists(p / "molten.json", ec)) return p;
    if (fs::exists(p / ".git", ec)) return p;
    if (p == p.parent_path()) break;
  }
  return start;
}

// The branch checked out where `dir` is, or empty when there's none or HEAD is detached. Read from .git, not git.
std::string git_branch(const fs::path& dir) {
  std::error_code ec;
  for (fs::path p = real(dir);; p = p.parent_path()) {
    fs::path git = p / ".git";
    if (fs::is_directory(git, ec) || fs::is_regular_file(git, ec)) {
      fs::path head = git / "HEAD";
      if (fs::is_regular_file(git, ec)) {
        std::ifstream in(git);
        std::string line;
        std::getline(in, line);
        if (line.rfind("gitdir: ", 0) != 0) return "";
        fs::path to = line.substr(8);
        head = (to.is_absolute() ? to : p / to) / "HEAD";
      }
      std::ifstream in(head);
      std::string line;
      std::getline(in, line);
      return line.rfind("ref: refs/heads/", 0) == 0 ? clean_word(line.substr(16)) : "";
    }
    if (p == p.parent_path()) return "";
  }
}

std::string relative_to(const fs::path& file, const std::string& project) {
  std::string f = real(file).string();
  if (!project.empty() && project != "/" && f.size() > project.size() && f.compare(0, project.size(), project) == 0 && f[project.size()] == '/') return f.substr(project.size() + 1);
  return f == project ? "." : f;
}

std::string iso_now(std::string& day) {
  auto now = std::chrono::system_clock::now();
  std::time_t secs = std::chrono::system_clock::to_time_t(now);
  long ms = long(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
  std::tm tm{};
  gmtime_r(&secs, &tm);
  char buf[40];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", &tm);
  day = std::string(buf, 10);
  char out[48];
  std::snprintf(out, sizeof out, "%s.%03ldZ", buf, ms);
  return out;
}

fs::path activity_folder() {
  std::string dir = env("KEEL_ACTIVITY_DIR");
  if (!dir.empty()) return fs::absolute(dir);
  std::string home = env("HOME");
  return home.empty() ? fs::path() : fs::path(home) / ".keel" / "activity";
}

struct Event {
  std::string kind, text, project, cwd, branch;
  std::vector<std::string> files;  // Relative to cwd where they're under it.
  std::string to, of;              // A note's agent, and the note a delivery answers.
};

std::string json_or_null(const std::string& s) { return s.empty() ? "null" : json_string(s); }

// One line, at most kLineMax bytes with its newline: files are left out from the end, and counted in "more", to fit.
std::string make_line(const std::string& t, const Agent& agent, const Event& e) {
  std::string head = std::string("{\"schema\":\"") + kSchema + "\",\"t\":" + json_string(t) + ",\"agent\":{\"id\":" + json_string(agent.id) + ",\"name\":" + json_string(agent.name) +
                     ",\"provider\":" + json_string(agent.provider) + "},\"parent\":" + json_or_null(agent.parent) + ",\"project\":" + json_string(e.project) + ",\"cwd\":" + json_string(e.cwd) +
                     ",\"branch\":" + json_or_null(e.branch) + ",\"kind\":" + json_string(e.kind) + ",\"files\":[";
  for (std::string body = e.text;; body = cut(body, body.size() - std::min<size_t>(body.size(), 16))) {
    for (size_t keep = e.files.size();; keep -= 1) {
      std::string line = head;
      for (size_t i = 0; i < keep; i += 1) line += (i > 0 ? "," : "") + json_string(e.files[i]);
      line += "],\"text\":" + json_string(body);
      if (!e.to.empty()) line += ",\"to\":" + json_string(e.to);
      if (!e.of.empty()) line += ",\"of\":" + json_string(e.of);
      if (keep < e.files.size()) line += ",\"more\":" + std::to_string(e.files.size() - keep);
      line += "}";
      if (line.size() + 1 <= kLineMax) return line;
      if (keep == 0) break;
    }
    if (body.empty()) return "";
  }
}

// One write on an O_APPEND descriptor: whole lines, whoever else is writing.
bool append_line(const std::string& line, const std::string& day, std::string& where) {
  fs::path dir = activity_folder();
  if (dir.empty() || line.empty()) return false;
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) {
    fs::create_directories(dir, ec);
    ::chmod(dir.c_str(), 0700);
  }
  fs::path file = dir / (day + ".jsonl");
  where = file.string();
  if (fs::file_size(file, ec) >= kDayMax && !ec) return false;
  int fd = ::open(file.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
  if (fd < 0) return false;
  std::string bytes = line + "\n";
  ssize_t n = ::write(fd, bytes.data(), bytes.size());
  ::close(fd);
  return n == ssize_t(bytes.size());
}

// The event as the agent in the environment, from the current folder.
bool post(Event e, std::string& line, std::string& where) {
  std::error_code ec;
  fs::path cwd = real(fs::current_path(ec));
  e.cwd = cwd.string();
  e.branch = git_branch(cwd);
  if (e.project.empty()) e.project = project_of(cwd).string();
  std::string day;
  std::string t = iso_now(day);
  line = make_line(t, agent_from_env(), e);
  return append_line(line, day, where);
}

bool is_kind(const std::string& k) {
  return std::any_of(std::begin(kKinds), std::end(kKinds), [&](const char* x) { return k == x; });
}

// --since: 30s, 10m, 2h or 3d ago, a UTC time such as 2026-11-03 or 2026-11-03T14:02, or `all`. Out is in the lines'
// own form, so times compare as text.
bool since_time(const std::string& given, std::string& out) {
  if (given == "all") {
    out.clear();
    return true;
  }
  auto now = std::chrono::system_clock::now();
  if (!given.empty() && std::isdigit(static_cast<unsigned char>(given[0])) && std::strchr("smhd", given.back()) != nullptr && given.find_first_not_of("0123456789") == given.size() - 1) {
    long long n = std::atoll(given.c_str());
    long long unit = given.back() == 's' ? 1 : given.back() == 'm' ? 60 : given.back() == 'h' ? 3600 : 86400;
    std::time_t at = std::chrono::system_clock::to_time_t(now) - std::time_t(n * unit);
    std::tm tm{};
    gmtime_r(&at, &tm);
    char buf[40];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    out = buf;
    return true;
  }
  static const std::string shape = "0000-01-01T00:00:00.000";
  std::string s = given;
  if (!s.empty() && (s.back() == 'Z' || s.back() == 'z')) s.pop_back();
  if (s.size() > 10 && s[10] == ' ') s[10] = 'T';
  if (s.size() < 10 || s.size() > shape.size()) return false;
  for (size_t i = 0; i < s.size(); i += 1) {
    bool digit = std::isdigit(static_cast<unsigned char>(shape[i]));
    if (digit ? !std::isdigit(static_cast<unsigned char>(s[i])) : s[i] != shape[i]) return false;
  }
  out = s + shape.substr(s.size()) + "Z";
  return true;
}

struct Filter {
  std::string since, project, project_path, agent;
  bool keeps(const JsonValue& v) const {
    if (v.str("schema") != kSchema) return false;
    if (!since.empty() && v.str("t") < since) return false;
    std::string p = v.str("project");
    if (!project.empty() && p != project && p != project_path && fs::path(p).filename().string() != project) return false;
    if (!agent.empty()) {
      const JsonValue* a = v.find("agent");
      std::string id = a != nullptr ? a->str("id") : "", name = a != nullptr ? a->str("name") : "";
      if (id != agent && name != agent && v.str("to") != agent && !(agent.size() >= 4 && id.rfind(agent, 0) == 0)) return false;
    }
    return true;
  }
};

void print_line(const std::string& raw, const JsonValue& v, bool json) {
  if (json) {
    std::fwrite(raw.data(), 1, raw.size(), stdout);
    std::fputc('\n', stdout);
    return;
  }
  std::string t = v.str("t");
  std::string when = t.size() >= 19 ? t.substr(0, 10) + " " + t.substr(11, 8) : t;
  const JsonValue* a = v.find("agent");
  std::string name = a != nullptr ? a->str("name") : "";
  std::string project = fs::path(v.str("project")).filename().string();
  std::string to = v.str("to").empty() ? "" : "to " + v.str("to") + ": ";
  std::printf("%s  %-16s %-8s %-14s %s%s\n", when.c_str(), name.c_str(), v.str("kind").c_str(), project.c_str(), to.c_str(), v.str("text").c_str());
  std::string files;
  if (const JsonValue* f = v.find("files")) {
    for (const JsonValue& x : f->items) files += (files.empty() ? "" : ", ") + x.text;
  }
  long long more = v.num("more");
  if (more > 0) files += " (and " + std::to_string(more) + " more)";
  if (!files.empty()) std::printf("    %s\n", files.c_str());
}

// Whole lines out of `buffer`, the part after the last newline kept for the next read.
void take_lines(std::string& buffer, const Filter& f, bool json) {
  size_t at = 0;
  for (size_t nl; (nl = buffer.find('\n', at)) != std::string::npos; at = nl + 1) {
    std::string raw = buffer.substr(at, nl - at);
    JsonValue v;
    if (!raw.empty() && parse_json(raw, v) && f.keeps(v)) print_line(raw, v, json);
  }
  buffer.erase(0, at);
}

std::string today() {
  std::string day;
  iso_now(day);
  return day;
}

int read_activity(int argc, char** argv) {
  bool json = false, follow = false;
  std::string since_given = "1d", project, agent;
  for (int i = 2; i < argc; i += 1) {
    std::string s = argv[i];
    if (s == "--json") json = true;
    else if (s == "--follow") follow = true;
    else if (s == "--since" && i + 1 < argc) since_given = argv[++i];
    else if (s == "--project" && i + 1 < argc) project = argv[++i];
    else if (s == "--agent" && i + 1 < argc) agent = argv[++i];
    else return usage("molten activity [--follow] [--since T] [--project P] [--agent A] [--json], molten activity post KIND TEXT [--files F...] [--project P], or molten activity note TO TEXT", json);
  }
  Filter f;
  if (!since_time(since_given, f.since)) return usage("--since takes 30s, 10m, 2h, 3d, a UTC time such as 2026-11-03T14:02, or all", json);
  f.project = project;
  f.agent = agent;
  std::error_code ec;
  if (!project.empty() && fs::exists(project, ec)) f.project_path = real(project).string();
  fs::path dir = activity_folder();
  if (dir.empty()) return tool_error(Code::MOL0603, "~/.keel/activity", "no activity folder: set KEEL_ACTIVITY_DIR or HOME", json);
  std::vector<std::string> days;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    std::string name = e.path().filename().string();
    if (name.size() == 16 && name.compare(10, 6, ".jsonl") == 0 && (f.since.empty() || name.substr(0, 10) >= f.since.substr(0, 10))) days.push_back(name.substr(0, 10));
  }
  std::sort(days.begin(), days.end());
  std::string day = today();
  uintmax_t offset = 0;
  std::string buffer;
  for (const std::string& d : days) {
    std::ifstream in(dir / (d + ".jsonl"), std::ios::binary);
    std::stringstream all;
    all << in.rdbuf();
    std::string text = all.str();
    if (d == day) offset = text.size();
    buffer = text;
    take_lines(buffer, f, json);
    if (d != day) buffer.clear();
  }
  std::fflush(stdout);
  if (!follow) return 0;
  // Like tail -f: new bytes of today's file, then the next day's when the date turns.
  for (;;) {
    ::usleep(200 * 1000);
    std::string now_day = today();
    for (bool last = false; !last;) {
      last = now_day == day;
      fs::path file = dir / (day + ".jsonl");
      uintmax_t size = fs::file_size(file, ec);
      if (!ec && size > offset) {
        std::ifstream in(file, std::ios::binary);
        in.seekg(std::streamoff(offset));
        std::string more(size_t(size - offset), '\0');
        in.read(more.data(), std::streamsize(more.size()));
        more.resize(size_t(in.gcount()));
        offset += more.size();
        buffer += more;
        take_lines(buffer, f, json);
        if (std::fflush(stdout) != 0) return 0;
      }
      if (!last) {
        day = now_day;
        offset = 0;
        buffer.clear();
      }
    }
  }
}

std::string cwd_now() {
  std::error_code ec;
  return real(fs::current_path(ec)).string();
}

// `post KIND TEXT` and `note TO TEXT`: one line, as the agent in the environment.
int post_activity(int argc, char** argv, bool note) {
  const char* const form = note ? "molten activity note TO TEXT [--project P] [--json]: TO is the agent's id or name, TEXT at most 500 characters"
                                : "molten activity post KIND TEXT [--files F...] [--project P] [--json]: KIND is start, step, edit, run, result, done or blocked";
  bool json = false;
  std::vector<std::string> plain, files;
  std::string project;
  for (int i = 3; i < argc; i += 1) {
    std::string s = argv[i];
    if (s == "--json") json = true;
    else if (s == "--project" && i + 1 < argc) project = argv[++i];
    else if (s == "--files" && !note) {
      while (i + 1 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) files.push_back(argv[++i]);
    } else if (s.rfind("--", 0) == 0) return usage(form, json);
    else plain.push_back(s);
  }
  if (plain.size() != 2 || (note ? clean_word(plain[0]).empty() : !is_kind(plain[0]))) return usage(form, json);
  Event e;
  e.kind = note ? "note" : plain[0];
  e.text = clean_text(plain[1], note);
  if (e.text.empty()) return usage("activity " + std::string(note ? "note" : "post") + " takes a short line of text, in plain words", json);
  if (note) e.to = clean_word(plain[0]);
  std::error_code ec;
  if (!project.empty()) e.project = fs::exists(project, ec) ? real(project).string() : clean_word(project);
  std::string cwd = cwd_now();
  for (const std::string& file : files) e.files.push_back(relative_to(file, cwd));
  std::string line, where;
  if (!post(e, line, where)) return tool_error(Code::MOL0603, where.empty() ? "~/.keel/activity" : where, "couldn't add to the activity log", json);
  if (json) std::printf("{\"ok\":true,\"file\":%s,\"line\":%s}\n", json_string(where).c_str(), line.c_str());
  else std::printf("%s\n", where.c_str());
  return 0;
}

}  // namespace

void activity_touch(const std::string& path) { g_touched.push_back(real(path).string()); }

void activity_after(int argc, char** argv, int code) {
  if (argc < 2) return;
  std::string command = argv[1];
  Args a = parse_args(argc, argv);
  std::string kind, text;
  std::vector<std::string> files = g_touched;
  std::error_code ec;
  fs::path at = fs::current_path(ec);
  std::string failed = code == 0 ? "" : ": failed";
  auto many = [&](const std::string& what) { return what + ": " + std::to_string(files.size()) + (files.size() == 1 ? " file" : " files"); };
  if (command == "fmt" && a.write && !files.empty()) kind = "edit", text = many("fmt --write");
  else if (command == "lint" && a.fix && !files.empty()) kind = "edit", text = many("lint --fix");
  else if (command == "project" && !a.plain.empty() && (a.plain[0] == "set" || a.plain[0] == "unset") && !files.empty()) {
    kind = "edit";
    text = "project";
    for (const std::string& p : a.plain) text += " " + p;
    if (!a.target.empty()) text += " --target " + a.target;
    at = files[0];
  } else if (command == "build" && !a.plain.empty() && !a.out.empty()) {
    kind = "run";
    at = a.plain[0];
    files = {real(a.out).string()};
    text = "build --target " + a.target + (a.play ? " --play " : " ") + relative_to(a.plain[0], cwd_now()) + failed;
  } else if (command == "tools" && !a.plain.empty() && (a.plain[0] == "install" || a.plain[0] == "remove" || a.plain[0] == "update")) {
    kind = "run";
    text = "tools " + a.plain[0] + (a.plain.size() > 1 ? " " + a.plain[1] : "") + (a.opt("role").empty() ? "" : " --role " + a.opt("role")) + failed;
    if (!tools_folder().empty()) files = {tools_folder().string()};
  } else if (command == "new" && code == 0 && a.plain.size() == 1) {
    kind = "edit";
    at = a.plain[0];
    files = {real(a.plain[0]).string()};
    text = "new " + a.plain[0];
  } else if (command == "step" && code == 0 && (!a.opt("save").empty() || !a.opt("replay").empty())) {
    kind = "edit";
    at = a.opt("save", a.opt("replay"));
    files = {real(at).string()};
    text = "step --save";
  } else if (command == "import" && code == 0 && a.plain.size() == 1 && a.opt("watch").empty() && !files.empty()) {
    kind = "edit";
    at = files[0];
    text = "import " + relative_to(a.plain[0], cwd_now());
  } else if (command == "replay" && code == 0 && !a.plain.empty() && (!a.opt("save").empty() || a.update || a.mark_fail)) {
    kind = "edit";
    at = a.opt("save", a.plain[0]);
    files = {real(at).string()};
    text = a.mark_fail ? "replay --mark-fail" : a.update ? "replay --update" : "replay --save";
  }
  if (kind.empty()) return;
  Event e;
  e.kind = kind;
  e.text = clean_text(text);
  e.project = project_of(at).string();
  std::string cwd = cwd_now();
  for (const std::string& f : files) {
    std::string r = relative_to(f, cwd);
    if (std::find(e.files.begin(), e.files.end(), r) == e.files.end()) e.files.push_back(r);
  }
  std::string line, where;
  post(e, line, where);
}

int run_activity(int argc, char** argv) {
  if (argc >= 3 && std::strcmp(argv[2], "post") == 0) return post_activity(argc, argv, false);
  if (argc >= 3 && std::strcmp(argv[2], "note") == 0) return post_activity(argc, argv, true);
  return read_activity(argc, argv);
}

}  // namespace molten
