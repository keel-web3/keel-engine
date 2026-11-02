// State, op log, undo and crash recovery. [private]
#include "engine.hpp"
#include "platform.hpp"
#include "sha256.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <thread>

namespace fs = std::filesystem;

static const int kMaxPathDepth = 128;
static const int64_t kDebounceMs = 400;

bool readFile(const fs::path& path, std::string& out) {
  FILE* f = plat::openFile(path, "rb");
  if (!f) return false;
  out.clear();
  char buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  bool ok = !ferror(f);
  fclose(f);
  return ok;
}

void atomicWrite(const fs::path& path, const std::string& data) {
  fs::path temp = path;
  temp += ".tmp" + std::to_string(plat::currentPid());
  FILE* f = plat::openFile(temp, "wb");
  if (!f) throw CoreError("io", "can't write " + plat::toUtf8(temp));
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  plat::syncFile(f);
  fclose(f);
  std::error_code ec;
  if (ok)
    for (int i = 0; i < 20; i++) { // on Windows a reader holding the target briefly blocks the rename
      fs::rename(temp, path, ec);
      if (!ec) return;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  fs::remove(temp, ec);
  throw CoreError("io", "can't write " + plat::toUtf8(path));
}

bool safeName(const std::string& n) {
  if (n.empty() || n.size() > 128 || n[0] == '.' || n.back() == '.' || n.back() == ' ') return false;
  for (unsigned char c : n)
    if (!(isalnum(c) || c == '-' || c == '_' || c == '.' || c == ' ')) return false;
  std::string stem = n.substr(0, n.find('.'));
  for (auto& c : stem) c = char(tolower((unsigned char)c));
  static const char* reserved[] = {"con", "prn", "aux", "nul"}; // Windows device names
  for (auto r : reserved) if (stem == r) return false;
  return !((stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && stem.size() == 4 && isdigit((unsigned char)stem[3]));
}

Json Op::toJson() const {
  Json j;
  j["id"] = id;
  j["parent"] = parent;
  j["actor"] = actor;
  j["group"] = group ? Json(group) : Json();
  j["at"] = at;
  j["path"] = path;
  if (before) j["before"] = *before;
  if (after) j["after"] = *after;
  j["head"] = head;
  if (!label.empty()) j["label"] = label;
  if (undoes) j["undoes"] = undoes;
  if (redoes) j["redoes"] = redoes;
  if (batch) j["batch"] = batch;
  return j;
}

bool Op::fromJson(const Json& j, Op& o) {
  auto integer = [&](const char* k, int64_t& out, bool required) {
    const Json* v = j.find(k);
    if (!v || v->isNull()) return !required;
    if (!v->isInt()) return false;
    out = v->asInt();
    return true;
  };
  auto text = [&](const char* k, std::string& out, bool required) {
    const Json* v = j.find(k);
    if (!v) return !required;
    if (!v->isString()) return false;
    out = v->asString();
    return true;
  };
  if (!integer("id", o.id, true) || !integer("parent", o.parent, true) || !integer("at", o.at, true) ||
      !integer("head", o.head, true) || !integer("group", o.group, false) || !integer("undoes", o.undoes, false) ||
      !integer("redoes", o.redoes, false) || !integer("batch", o.batch, false) || !text("actor", o.actor, true) ||
      !text("path", o.path, true) || !text("label", o.label, false))
    return false;
  if (auto v = j.find("before")) o.before = *v;
  if (auto v = j.find("after")) o.after = *v;
  return true;
}

static std::vector<std::string> splitPath(const std::string& path) {
  std::vector<std::string> keys;
  size_t b = 0;
  for (;;) {
    size_t e = path.find('/', b);
    std::string k = path.substr(b, e == std::string::npos ? e : e - b);
    if (k.empty()) throw CoreError("bad_path", "empty key in path '" + path + "'");
    keys.push_back(std::move(k));
    if (e == std::string::npos) break;
    b = e + 1;
  }
  if (int(keys.size()) > kMaxPathDepth) throw CoreError("bad_path", "path too deep");
  return keys;
}

/** The object holding the path's last key, or null. */
static Json* parentOf(Json& root, const std::vector<std::string>& keys) {
  Json* j = &root;
  for (size_t i = 0; i + 1 < keys.size(); i++) {
    if (!j->isObject()) return nullptr;
    auto it = j->asObject().find(keys[i]);
    if (it == j->asObject().end()) return nullptr;
    j = &it->second;
  }
  return j->isObject() ? j : nullptr;
}

int64_t Engine::nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

Engine::Engine(fs::path project) : project_(std::move(project)) {}
Engine::~Engine() { if (log_) fclose(log_); }

std::string Engine::digest() const { return sha256Hex(state_.dump()); }

const Json& Engine::get(const std::string& path) const {
  if (path.empty()) return state_;
  const Json* j = &state_;
  for (auto& k : splitPath(path)) {
    j = j->find(k);
    if (!j) throw CoreError("no_path", "no value at '" + path + "'");
  }
  return *j;
}

void Engine::checkGroup(int64_t group, const std::string& actor, uint64_t session) const {
  if (!group) return;
  auto it = groups_.find(group);
  if (it == groups_.end()) throw CoreError("no_group", "group " + std::to_string(group) + " isn't open");
  if (it->second.actor != actor || it->second.session != session)
    throw CoreError("bad_group", "group " + std::to_string(group) + " belongs to another session");
}

Op Engine::makeOp(const std::string& path, std::optional<Json> before, std::optional<Json> after,
                  const std::string& actor, int64_t group, uint64_t session) {
  checkGroup(group, actor, session);
  Op o;
  o.id = int64_t(ops_.size()) + 1;
  o.parent = head_;
  o.actor = actor;
  o.group = group;
  if (group) o.label = groups_[group].label;
  o.at = nowMs();
  o.path = path;
  o.before = std::move(before);
  o.after = std::move(after);
  o.head = o.id;
  return o;
}

Op Engine::set(const std::string& path, const Json& value, const std::string& actor, int64_t group, uint64_t session) {
  auto keys = splitPath(path);
  Json* parent = parentOf(state_, keys);
  if (!parent) throw CoreError("no_path", "no object to hold '" + path + "'");
  std::optional<Json> before;
  if (auto v = parent->find(keys.back())) before = *v;
  Op o = makeOp(path, std::move(before), value, actor, group, session);
  appendLog({o});
  record(o);
  return o;
}

Op Engine::erase(const std::string& path, const std::string& actor, int64_t group, uint64_t session) {
  auto keys = splitPath(path);
  Json* parent = parentOf(state_, keys);
  const Json* v = parent ? parent->find(keys.back()) : nullptr;
  if (!v) throw CoreError("no_path", "no value at '" + path + "'");
  Op o = makeOp(path, *v, std::nullopt, actor, group, session);
  appendLog({o});
  record(o);
  return o;
}

int64_t Engine::groupBegin(const std::string& label, const std::string& actor, uint64_t session) {
  int64_t g = nextGroup_++;
  groups_[g] = {label, actor, session, 0};
  return g;
}

int64_t Engine::groupEnd(int64_t group, const std::string& actor, uint64_t session) {
  if (!group) throw CoreError("no_group", "no group given");
  checkGroup(group, actor, session);
  int64_t n = groups_[group].count;
  groups_.erase(group);
  return n;
}

void Engine::dropSessionGroups(uint64_t session) {
  for (auto it = groups_.begin(); it != groups_.end();)
    it = it->second.session == session ? groups_.erase(it) : std::next(it);
}

// True if another actor has an effective change on this path, above or below it, newer than x.
bool Engine::overlapChanged(const Op& x) const {
  auto newer = [&](const std::vector<Touch>& ts) {
    for (size_t i = ts.size(); i-- > 0 && ts[i].id > x.id;)
      if (ts[i].actor != x.actor) return true;
    return false;
  };
  for (size_t p = x.path.find('/');; p = x.path.find('/', p + 1)) {
    auto it = touches_.find(x.path.substr(0, p));
    if (it != touches_.end() && newer(it->second)) return true;
    if (p == std::string::npos) break;
  }
  std::string prefix = x.path + "/";
  for (auto it = touches_.lower_bound(prefix); it != touches_.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
    if (newer(it->second)) return true;
  return false;
}

void Engine::addTouch(const Op& o, int64_t id) { touches_[o.path].push_back({id, o.actor}); }

void Engine::removeTouch(const Op& o) {
  auto it = touches_.find(o.path);
  if (it == touches_.end()) return;
  auto& ts = it->second;
  for (size_t i = ts.size(); i-- > 0;)
    if (ts[i].id == o.id) { ts.erase(ts.begin() + long(i)); break; }
  if (ts.empty()) touches_.erase(it);
}

// Never fails: a recovering log replays over a scene.json that may already hold some of it, where a missing parent
// means a later op in the log removes that branch anyway.
void Engine::applyToState(const Op& o) {
  auto keys = splitPath(o.path);
  Json* parent = parentOf(state_, keys);
  if (!parent) return;
  if (o.after) parent->asObject()[keys.back()] = *o.after;
  else parent->asObject().erase(keys.back());
}

void Engine::appendLog(const std::vector<Op>& ops) {
  std::string lines;
  for (auto& o : ops) { lines += o.toJson().dump(); lines += '\n'; }
  if (fwrite(lines.data(), 1, lines.size(), log_) != lines.size()) throw CoreError("io", "can't write the op log");
  plat::syncFile(log_);
}

// All in-memory effects of a logged op, shared by the live path and recovery.
void Engine::record(const Op& in) {
  ops_.push_back(in);
  const Op& o = ops_.back();
  tips_.erase(o.parent);
  tips_.insert(o.id);
  head_ = o.head;
  tip_ = o.id;
  if (o.group >= nextGroup_) nextGroup_ = o.group + 1;
  applyToState(o);
  bool continuing = prevBatch_ > 0 && o.batch == prevBatch_ - 1; // rest of a group: its entry has already moved
  prevBatch_ = o.batch;
  auto& st = stacks_[o.actor];
  auto moveEntry = [&](std::vector<Entry>& from, std::vector<Entry>& to, int64_t id) {
    for (size_t i = from.size(); i-- > 0;)
      if (std::find(from[i].ops.begin(), from[i].ops.end(), id) != from[i].ops.end()) {
        to.push_back(std::move(from[i]));
        from.erase(from.begin() + long(i));
        return;
      }
  };
  if (o.undoes) {
    removeTouch(op(o.undoes));
    if (!continuing) moveEntry(st.undo, st.redo, o.undoes);
  } else if (o.redoes) {
    if (!continuing) moveEntry(st.redo, st.undo, o.redoes);
    if (o.head == o.redoes) addTouch(op(o.redoes), o.redoes); // head went forward to the original
    else {
      addTouch(o, o.id); // replayed as a new op, which undo must now find instead
      if (!st.undo.empty()) std::replace(st.undo.back().ops.begin(), st.undo.back().ops.end(), o.redoes, o.id);
    }
  } else {
    addTouch(o, o.id);
    st.redo.clear();
    if (auto g = groups_.find(o.group); g != groups_.end()) g->second.count++;
    bool merged = false;
    if (o.group)
      for (size_t i = st.undo.size(); i-- > 0;)
        if (st.undo[i].group == o.group) {
          st.undo[i].ops.push_back(o.id);
          std::rotate(st.undo.begin() + long(i), st.undo.begin() + long(i) + 1, st.undo.end());
          merged = true;
          break;
        }
    if (!merged) st.undo.push_back({o.group, {o.id}});
  }
  markDirty();
}

void Engine::markDirty() { if (!sceneDue_) sceneDue_ = nowMs() + kDebounceMs; }

HistoryResult Engine::undo(const std::string& actor) {
  auto it = stacks_.find(actor);
  if (it == stacks_.end() || it->second.undo.empty()) throw CoreError("nothing_to_undo", actor + " has nothing to undo");
  Entry& e = it->second.undo.back();
  HistoryResult r;
  for (int64_t id : e.ops)
    if (overlapChanged(op(id))) r.conflicts.push_back(id);
  if (!r.conflicts.empty()) { // the whole group stands; the next undo moves on to the actor's older work
    it->second.undo.pop_back();
    return r;
  }
  // Consecutive at the top of the line: head can simply go back.
  bool atTop = true;
  int64_t h = head_;
  for (size_t i = e.ops.size(); i-- > 0;) {
    if (e.ops[i] != h) { atTop = false; break; }
    h = op(h).parent;
  }
  int64_t id = int64_t(ops_.size()), parent = atTop ? tip_ : head_, at = nowMs();
  for (size_t i = e.ops.size(); i-- > 0;) {
    const Op& x = op(e.ops[i]);
    Op o;
    o.id = ++id;
    o.parent = parent;
    o.actor = actor;
    o.group = x.group;
    o.label = x.label;
    o.at = at;
    o.path = x.path;
    o.before = x.after;
    o.after = x.before;
    o.undoes = x.id;
    o.head = atTop ? x.parent : o.id;
    o.batch = int64_t(i);
    parent = o.id;
    r.ops.push_back(std::move(o));
    r.done.push_back(x.id);
  }
  appendLog(r.ops);
  for (auto& o : r.ops) record(o);
  return r;
}

HistoryResult Engine::redo(const std::string& actor) {
  auto it = stacks_.find(actor);
  if (it == stacks_.end() || it->second.redo.empty()) throw CoreError("nothing_to_redo", actor + " has nothing to redo");
  Entry& e = it->second.redo.back();
  HistoryResult r;
  for (int64_t id : e.ops)
    if (overlapChanged(op(id))) r.conflicts.push_back(id);
  if (!r.conflicts.empty()) {
    it->second.redo.pop_back();
    return r;
  }
  // If head is exactly where these ops started, head can go forward onto them again.
  bool forward = true;
  int64_t h = head_;
  for (int64_t id : e.ops) {
    if (op(id).parent != h) { forward = false; break; }
    h = id;
  }
  int64_t id = int64_t(ops_.size()), parent = forward ? tip_ : head_, at = nowMs();
  for (size_t i = 0; i < e.ops.size(); i++) {
    const Op& x = op(e.ops[i]);
    Op o;
    o.id = ++id;
    o.parent = parent;
    o.actor = actor;
    o.group = x.group;
    o.label = x.label;
    o.at = at;
    o.path = x.path;
    o.before = x.before;
    o.after = x.after;
    o.redoes = x.id;
    o.head = forward ? x.id : o.id;
    o.batch = int64_t(e.ops.size() - 1 - i);
    parent = o.id;
    r.ops.push_back(std::move(o));
    r.done.push_back(x.id);
  }
  appendLog(r.ops);
  for (auto& o : r.ops) record(o);
  return r;
}

std::vector<const Op*> Engine::history(int64_t limit, int64_t before) const {
  std::vector<const Op*> out;
  int64_t last = int64_t(ops_.size());
  if (before > 0 && before - 1 < last) last = before - 1;
  for (int64_t id = last; id >= 1 && int64_t(out.size()) < limit; id--) out.push_back(&op(id));
  return out;
}

void Engine::writeMark(const std::string& scene, const std::string& prev) {
  Json m;
  m["scene"] = scene;
  m["prev"] = prev;
  atomicWrite(localDir() / "scene.mark.json", m.pretty() + "\n");
}

// The mark goes first and names both digests, so a crash between the two writes still recognises scene.json.
void Engine::flushScene() {
  if (!sceneDue_) return;
  std::string d = digest();
  writeMark(d, sceneDigest_);
  atomicWrite(project_ / "scene.json", state_.pretty() + "\n");
  sceneDigest_ = d;
  sceneDue_ = 0;
}

static void ensureGitignore(const fs::path& project) {
  fs::path p = project / ".gitignore";
  std::string text;
  readFile(p, text);
  size_t b = 0;
  while (b < text.size()) {
    size_t e = text.find('\n', b);
    if (e == std::string::npos) e = text.size();
    std::string line = text.substr(b, e - b);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line == ".keel/local/" || line == ".keel/local" || line == "/.keel/local/" || line == "/.keel/local") return;
    b = e + 1;
  }
  if (!text.empty() && text.back() != '\n') text += '\n';
  atomicWrite(p, text + ".keel/local/\n");
}

// Valid ops from the log. A last line that doesn't parse is a write the crash cut short, and so is a batch missing its
// end; neither was announced, so both are cut from the file. Damage anywhere else stops Core rather than lose ops.
void Engine::loadLog(std::vector<Op>& out) {
  fs::path p = localDir() / "ops.jsonl";
  std::string text;
  if (!readFile(p, text)) return;
  std::vector<size_t> ends; // file offset after each good line
  size_t b = 0;
  int lineNo = 0;
  while (b < text.size()) {
    lineNo++;
    size_t e = text.find('\n', b);
    Json j;
    Op o;
    bool ok = e != std::string::npos && Json::parse(std::string_view(text).substr(b, e - b), j) && Op::fromJson(j, o) &&
              o.id == int64_t(out.size()) + 1;
    if (!ok) {
      if (e == std::string::npos || e + 1 == text.size()) break;
      throw std::runtime_error("ops.jsonl is damaged at line " + std::to_string(lineNo));
    }
    out.push_back(std::move(o));
    ends.push_back(e + 1);
    b = e + 1;
  }
  if (!out.empty() && out.back().batch > 0) {
    int64_t want = out.back().batch;
    while (!out.empty() && out.back().batch == want) { out.pop_back(); ends.pop_back(); want++; }
  }
  size_t good = ends.empty() ? 0 : ends.back();
  if (good != text.size()) {
    fprintf(stderr, "keel-core: dropped %zu bytes of unfinished log\n", text.size() - good);
    fs::resize_file(p, good);
  }
}

void Engine::open() {
  fs::create_directories(localDir());
  plat::makePrivateDir(localDir());
  ensureGitignore(project_);

  fs::path scenePath = project_ / "scene.json", logPath = localDir() / "ops.jsonl", markPath = localDir() / "scene.mark.json";
  std::string text, err;
  if (readFile(scenePath, text)) {
    Json j;
    if (!Json::parse(text, j, &err)) throw std::runtime_error("scene.json: " + err);
    if (!j.isObject()) throw std::runtime_error("scene.json: the state must be an object");
    state_ = std::move(j);
  }
  sceneDigest_ = digest();

  // scene.json trails the log, so its digest should be one Core wrote. If not, someone changed the file while Core was
  // down. Their version wins: the log no longer describes it, so it's set aside and history starts again.
  bool foreign = false;
  std::string mark;
  if (readFile(markPath, mark)) {
    Json m;
    if (Json::parse(mark, m) && m.isObject()) {
      auto same = [&](const char* k) { auto v = m.find(k); return v && v->isString() && v->asString() == sceneDigest_; };
      foreign = !same("scene") && !same("prev");
    }
  }
  if (foreign && fs::exists(logPath)) {
    fs::path kept = localDir() / ("ops." + std::to_string(nowMs()) + ".jsonl");
    fs::rename(logPath, kept);
    fprintf(stderr, "keel-core: scene.json changed outside Core; old history kept in %s\n", plat::toUtf8(kept).c_str());
  }

  std::vector<Op> log;
  loadLog(log);
  ops_.reserve(log.size());
  for (auto& o : log) record(o);
  sceneDue_ = 0;

  log_ = plat::openFile(logPath, "ab");
  if (!log_) throw std::runtime_error("can't open " + plat::toUtf8(logPath));
  if (digest() != sceneDigest_) { sceneDue_ = 1; flushScene(); }
  else writeMark(sceneDigest_, sceneDigest_);
}

void Engine::close() {
  flushScene();
  if (log_) { plat::syncFile(log_); fclose(log_); log_ = nullptr; }
}
