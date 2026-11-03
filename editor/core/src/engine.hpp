// The project's state, op log and undo. No sockets here, so the tests can drive it directly. [private]
//
// Every op has a state: its parent's state plus its own change. `head` is the op whose state is live.
// Undoing the ops at the top of the line moves `head` back to where they started and records an inverse op on the old
// line, so a new op after that branches from `head`. Undoing an op with other actors' ops above it can't move `head`
// back, so its inverse goes on top as an ordinary step and becomes `head`. Either way, the log read in order
// reproduces the live state, which is what recovery relies on.
#pragma once
#include "json.hpp"
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

/** A refused call. `code` is the stable string for error.data.code. */
struct CoreError : std::runtime_error {
  std::string code;
  CoreError(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

bool readFile(const std::filesystem::path& path, std::string& out);
void atomicWrite(const std::filesystem::path& path, const std::string& data); // temp file, sync, rename
/** Layout and table names become file names, so only safe ones pass. */
bool safeName(const std::string& name);

struct Op {
  int64_t id = 0, parent = 0, group = 0;
  std::string actor, label, path;
  int64_t at = 0;                   // ms since 1970
  std::optional<Json> before, after; // empty means the key was absent
  int64_t undoes = 0, redoes = 0;   // set on the records undo and redo write
  int64_t head = 0;                 // head once this op landed
  int64_t batch = 0;                // ops still to come in the same write; a torn batch is dropped whole
  Json toJson() const;
  static bool fromJson(const Json& j, Op& out);
};

struct HistoryResult {
  std::vector<int64_t> done, conflicts; // ids the actor asked about
  std::vector<Op> ops;                  // records written, in order
};

class Engine {
public:
  explicit Engine(std::filesystem::path project);
  ~Engine();
  void open();  // loads scene.json and the log, recovering from a crash
  void close(); // flushes everything

  const std::filesystem::path& project() const { return project_; }
  std::filesystem::path localDir() const { return project_ / ".keel" / "local"; }

  const Json& get(const std::string& path) const; // "" is the whole document
  std::string digest() const;
  int64_t head() const { return head_; }
  size_t opCount() const { return ops_.size(); }

  Op set(const std::string& path, const Json& value, const std::string& actor, int64_t group = 0, uint64_t session = 0);
  Op erase(const std::string& path, const std::string& actor, int64_t group = 0, uint64_t session = 0);
  int64_t groupBegin(const std::string& label, const std::string& actor, uint64_t session = 0);
  int64_t groupEnd(int64_t group, const std::string& actor, uint64_t session = 0);
  void dropSessionGroups(uint64_t session);

  HistoryResult undo(const std::string& actor);
  HistoryResult redo(const std::string& actor);
  std::vector<const Op*> history(int64_t limit, int64_t before) const; // newest first
  std::vector<int64_t> heads() const { return {tips_.begin(), tips_.end()}; }

  /** ms timestamp the debounced scene.json write is due, or 0 when clean. */
  int64_t sceneDue() const { return sceneDue_; }
  void flushScene();
  static int64_t nowMs();

private:
  struct Touch { int64_t id; std::string actor; };
  struct Entry { int64_t group = 0; std::vector<int64_t> ops; };
  struct Stacks { std::vector<Entry> undo, redo; };
  struct Group { std::string label, actor; uint64_t session; int64_t count; };

  Op makeOp(const std::string& path, std::optional<Json> before, std::optional<Json> after, const std::string& actor,
            int64_t group, uint64_t session);
  void checkGroup(int64_t group, const std::string& actor, uint64_t session) const;
  const Op& op(int64_t id) const { return ops_[size_t(id - 1)]; }
  bool overlapChanged(const Op& x) const;
  void addTouch(const Op& o, int64_t id);
  void removeTouch(const Op& o);
  void applyToState(const Op& o);
  void appendLog(const std::vector<Op>& ops);
  void record(const Op& o);
  void markDirty();
  void writeMark(const std::string& scene, const std::string& prev);
  void loadLog(std::vector<Op>& out);

  std::filesystem::path project_;
  Json state_ = Json(Json::Object{});
  std::vector<Op> ops_;
  std::map<std::string, Stacks> stacks_;
  std::map<std::string, std::vector<Touch>> touches_; // effective changes by path, oldest first
  std::map<int64_t, Group> groups_;
  std::set<int64_t> tips_;
  int64_t head_ = 0, tip_ = 0, nextGroup_ = 1, prevBatch_ = 0;
  FILE* log_ = nullptr;
  int64_t sceneDue_ = 0;
  std::string sceneDigest_;
};
