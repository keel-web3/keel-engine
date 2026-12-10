// A thing's path to its bytes. The same recipe runs at one of four times, and the bits are the same in all of them:
//
//   live       in the engine, again each load or scene, pooled and reused
//   on_load    once a load, kept for that session
//   first_run  once, then from the cache. A bad entry or a changed engine is generated again, and a missing cache means live
//   build      read from a shipped pack. What the pack lacks generates live
//
// A result is plain bytes, one shared copy per key: the same key gives the same pointer while anyone holds it. Work that takes time runs a
// slice at a time through a Job, so a loader can show real progress and a page stays responsive.
#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "keel/generate/pack.hpp"
#include "keel/generate/path.hpp"
#include "keel/generate/plan.hpp"
#include "keel/generate/store.hpp"
#include "keel/generate/target.hpp"
#include "keel/json.hpp"

namespace keel::generate {

using Blob = std::shared_ptr<const Bytes>;

/** What a source sees: the path as asked, and every argument after defaults and fixes. */
struct Request {
  Path path;
  std::map<std::string, std::string> args;
  std::string arg(std::string_view name) const;
  double number(std::string_view name) const;
  /** The index of the segment called `name`, or "" when there's none. */
  std::string level() const;
  bool has_segment(std::string_view name) const;
};

/** One generation, a slice at a time. Drained, finish gives the bytes. */
class Task {
 public:
  virtual ~Task() = default;
  /** False once the work is done. */
  virtual bool step() = 0;
  virtual double progress() const = 0;
  virtual Bytes finish() = 0;
};

struct Source {
  /** Fills in the arguments a request left out. */
  std::map<std::string, std::string> defaults;
  /** Arguments that give identity: a selector leaving one of these open can't be listed ahead. */
  std::vector<std::string> identity;
  /** What `type: each` fills in. */
  std::vector<std::string> types;
  std::function<std::unique_ptr<Task>(const Request&)> start;
};

/** A task of one step, for work with no slices. */
std::unique_ptr<Task> once(std::function<Bytes()> work);

enum class From { pool, generated, cache, pack };
std::string_view from_name(From from);

struct Resolved {
  Request request;
  std::string key, source;
  Mode mode = Mode::live;
  bool pool = false;
  long long pool_bytes = 0;
  std::string texture;
};

struct Got {
  Blob bytes;
  From from = From::generated;
  Resolved resolved;
};

struct Stats {
  long long generated = 0, pool = 0, cache = 0, pack = 0, cache_bad = 0, cache_failed = 0, unprepared = 0, evicted = 0;
};

class Engine;

/** One path on its way. A hit is finished at once; otherwise call step until done. */
class Job {
 public:
  bool done() const { return task_ == nullptr || finished_; }
  void step();
  double progress() const { return done() ? 1 : task_->progress(); }
  /** Commits the result: the pool, then the cache. */
  Got finish();

 private:
  friend class Engine;
  Engine* engine_ = nullptr;
  Resolved resolved_;
  std::unique_ptr<Task> task_;
  bool finished_ = false;
  std::optional<Got> hit_;
};

struct Config {
  /** Empty: this build's own digest. */
  std::string engine_digest;
  TargetProfile target;
  /** May be null: first_run then means live. */
  Store* cache = nullptr;
  /** May be null: build then means live, with a warning. */
  const Pack* pack = nullptr;
  /** Told once a path of a `build` piece the pack can't give. Null: stderr. */
  std::function<void(const std::string&)> warn;
};

class Engine {
 public:
  explicit Engine(Config config);
  /** Every `build` path the target names that the pack doesn't hold. A release build refuses these. */
  std::vector<std::string> missing_from_pack(const Pack& pack) const;
  void add(std::string name, Source source);
  /** This build's engine digest. */
  static std::string_view built_digest();
  const std::string& engine_digest() const { return config_.engine_digest; }

  /** Defaults, fixes, prepare and the key, with nothing generated. */
  Resolved resolve(std::string_view path) const;
  Job begin(std::string_view path);
  /** begin and drain: everything in one call. */
  Got get(std::string_view path);

  /** A new scene: live results nobody pooled go. */
  void begin_scene();
  /** A new load: every result goes, as if the process had started again. */
  void begin_load();

  /** The concrete paths prepare lists for this mode, with `each` and ranges filled in. An open seed can't be listed: `build` refuses it (GEN205), and other modes leave it to run when asked. */
  std::vector<std::string> ahead(Mode mode) const;

  const Stats& stats() const { return stats_; }
  /** The running thing can be asked: target, engine digest, pool and counters as JSON. */
  json::Value report() const;
  /** Does this key have a shared copy alive? */
  std::size_t pool_bytes() const { return pooled_bytes_; }

 private:
  friend class Job;
  struct Held {
    Blob blob;
    bool pinned = false;
    long long budget = 0;
    std::uint64_t used = 0;
    std::string path;
  };
  const Source& source_of(const std::string& name) const;
  Got commit(const Resolved& r, Bytes bytes);
  void hold(const Resolved& r, const Blob& blob);
  std::optional<Got> find(const Resolved& r);
  void trim();

  Config config_;
  std::map<std::string, Source, std::less<>> sources_;
  std::map<std::string, Held, std::less<>> pool_;
  std::map<std::string, std::weak_ptr<const Bytes>, std::less<>> alive_;
  std::size_t pooled_bytes_ = 0;
  std::uint64_t clock_ = 0;
  Stats stats_;
  std::set<std::string> warned_;
};

/** Many paths behind one progress bar, a few slices at a time. */
class Loader {
 public:
  Loader(Engine& engine, std::vector<std::string> paths);
  /** Runs up to `slices` task steps. False once everything is in. */
  bool step(int slices = 1);
  /** 0..1, by paths done and the running task's own progress. */
  double progress() const;
  std::size_t count() const { return paths_.size(); }

 private:
  Engine& engine_;
  std::vector<std::string> paths_;
  std::size_t at_ = 0;
  std::optional<Job> job_;
};

}  // namespace keel::generate
