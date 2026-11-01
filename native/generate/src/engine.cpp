#include "keel/generate/engine.hpp"

#include <iostream>

#include <algorithm>

#include "keel/generate/error.hpp"
#include "keel_engine_digest.h"

namespace keel::generate {

std::string Request::arg(std::string_view name) const {
  const auto it = args.find(std::string(name));
  return it == args.end() ? std::string() : it->second;
}

double Request::number(std::string_view name) const {
  const std::string text = arg(name);
  try {
    return json::parse(text).as_number();
  } catch (const json::Error&) {
    fail("GEN201", path_text(path) + " needs a number for " + std::string(name));
  }
}

std::string Request::level() const {
  for (const Segment& s : path.segments) {
    if (s.name == "level") return s.index;
  }
  return "";
}

bool Request::has_segment(std::string_view name) const {
  return std::any_of(path.segments.begin(), path.segments.end(), [&](const Segment& s) { return s.name == name; });
}

namespace {

class Once final : public Task {
 public:
  explicit Once(std::function<Bytes()> work) : work_(std::move(work)) {}
  bool step() override {
    if (!ran_) { out_ = work_(); ran_ = true; }
    return false;
  }
  double progress() const override { return ran_ ? 1 : 0; }
  Bytes finish() override { return std::move(out_); }

 private:
  std::function<Bytes()> work_;
  Bytes out_;
  bool ran_ = false;
};

/** The largest number of paths one prepare line may list. */
constexpr long long kMostListed = 65536;

}  // namespace

std::unique_ptr<Task> once(std::function<Bytes()> work) { return std::make_unique<Once>(std::move(work)); }

std::string_view from_name(From from) {
  switch (from) {
    case From::pool: return "pool";
    case From::generated: return "generated";
    case From::cache: return "cache";
    case From::pack: return "pack";
  }
  return "generated";
}

std::string_view Engine::built_digest() { return KEEL_ENGINE_DIGEST; }

Engine::Engine(Config config) : config_(std::move(config)) {
  if (config_.engine_digest.empty()) config_.engine_digest = KEEL_ENGINE_DIGEST;
}

void Engine::add(std::string name, Source source) { sources_.insert_or_assign(std::move(name), std::move(source)); }

const Source& Engine::source_of(const std::string& name) const {
  const auto it = sources_.find(name);
  if (it == sources_.end()) fail("GEN202", name);
  return it->second;
}

Resolved Engine::resolve(std::string_view text) const {
  Resolved r;
  r.request.path = parse_path(text);
  r.source = r.request.path.thing;
  const Source& source = source_of(r.source);
  r.request.args = source.defaults;
  for (const auto& [name, value] : r.request.path.args) {
    long long lo = 0, hi = 0;
    if (value == "each" || parse_range(value, lo, hi)) fail("GEN201", std::string(text) + " is a selector: pin every argument to ask for one thing");
    r.request.args[name] = value;
  }
  // A path with its defaults filled in, so an argument left out and one written out are one thing to every selector.
  Path full = r.request.path;
  full.args = r.request.args;

  std::vector<const FixLine*> fixes;
  for (const FixLine& fix : config_.target.fix) {
    if (selects(fix.selector, full)) fixes.push_back(&fix);
  }
  std::stable_sort(fixes.begin(), fixes.end(), [](const FixLine* a, const FixLine* b) { return specificity(a->selector) < specificity(b->selector); });
  for (const FixLine* fix : fixes) {
    for (const auto& [name, value] : fix->args) r.request.args[name] = value;
    if (!fix->replace.empty()) {
      r.source = fix->replace;
      source_of(r.source);
      r.request.args["$source"] = r.source;
    }
  }

  r.mode = config_.target.generate;
  if (const PrepareLine* line = config_.target.prepare.find(full)) {
    if (line->mode) r.mode = *line->mode;
    r.pool = line->pool;
    r.pool_bytes = line->pool_bytes;
    r.texture = line->texture;
  }
  // A live texture is made per card: it can differ between machines, so it never rests anywhere.
  if (r.texture == "live") r.mode = Mode::live;
  r.key = cache_key(r.request.path, r.request.args, config_.engine_digest);
  return r;
}

std::optional<Got> Engine::find(const Resolved& r) {
  const auto alive = alive_.find(r.key);
  if (alive != alive_.end()) {
    if (Blob blob = alive->second.lock()) {
      stats_.pool += 1;
      hold(r, blob);
      return Got{std::move(blob), From::pool, r};
    }
  }
  if (r.mode == Mode::first_run && config_.cache != nullptr) {
    std::optional<Bytes> entry;
    try {
      entry = config_.cache->get(r.key);
    } catch (...) {
      stats_.cache_failed += 1;
    }
    if (entry) {
      if (std::optional<Bytes> bytes = open_entry(*entry)) {
        Blob blob = std::make_shared<const Bytes>(std::move(*bytes));
        stats_.cache += 1;
        alive_[r.key] = blob;
        hold(r, blob);
        return Got{std::move(blob), From::cache, r};
      }
      stats_.cache_bad += 1;
    }
  }
  if (r.mode == Mode::build) {
    if (config_.pack != nullptr) {
      if (const auto span = config_.pack->find(r.key)) {
        Blob blob = std::make_shared<const Bytes>(span->begin(), span->end());
        stats_.pack += 1;
        alive_[r.key] = blob;
        hold(r, blob);
        return Got{std::move(blob), From::pack, r};
      }
    }
    stats_.unprepared += 1;
    // Slow, not broken: a load carries on live, and says why it's slow once.
    const std::string path = path_text(r.request.path);
    if (warned_.insert(path).second) {
      const std::string line = "keel generate: " + path + " is `build` but not in the pack, so it generates live";
      if (config_.warn) config_.warn(line);
      else std::cerr << line << "\n";
    }
  }
  return std::nullopt;
}

void Engine::hold(const Resolved& r, const Blob& blob) {
  Held& held = pool_[r.key];
  if (held.blob == nullptr) pooled_bytes_ += blob->size();
  held.blob = blob;
  held.pinned = held.pinned || r.pool || r.mode == Mode::on_load;
  held.budget = r.pool_bytes;
  held.used = ++clock_;
  held.path = path_text(r.request.path);
  trim();
}

void Engine::trim() {
  // The pool's budget comes from the target. Pinned results are kept to their own line's budget, then to the target's, oldest first.
  const long long budget = config_.target.pool_bytes;
  while (budget > 0 && static_cast<long long>(pooled_bytes_) > budget) {
    auto oldest = pool_.end();
    for (auto it = pool_.begin(); it != pool_.end(); ++it) {
      if (it->second.pinned) continue;
      if (oldest == pool_.end() || it->second.used < oldest->second.used) oldest = it;
    }
    if (oldest == pool_.end()) break;
    pooled_bytes_ -= oldest->second.blob->size();
    pool_.erase(oldest);
    stats_.evicted += 1;
  }
  // A line's own budget.
  std::map<long long, long long> spent;
  for (const auto& [key, held] : pool_) {
    if (held.pinned && held.budget > 0) spent[held.budget] += static_cast<long long>(held.blob->size());
  }
  for (auto& [limit, total] : spent) {
    while (total > limit) {
      auto oldest = pool_.end();
      for (auto it = pool_.begin(); it != pool_.end(); ++it) {
        if (it->second.budget != limit || !it->second.pinned) continue;
        if (oldest == pool_.end() || it->second.used < oldest->second.used) oldest = it;
      }
      if (oldest == pool_.end()) break;
      total -= static_cast<long long>(oldest->second.blob->size());
      pooled_bytes_ -= oldest->second.blob->size();
      pool_.erase(oldest);
      stats_.evicted += 1;
    }
  }
}

Job Engine::begin(std::string_view path) {
  Job job;
  job.engine_ = this;
  job.resolved_ = resolve(path);
  if (std::optional<Got> hit = find(job.resolved_)) {
    job.hit_ = std::move(hit);
    return job;
  }
  job.task_ = source_of(job.resolved_.source).start(job.resolved_.request);
  return job;
}

void Job::step() {
  if (done()) return;
  if (!task_->step()) finished_ = true;
}

Got Job::finish() {
  if (hit_) return std::move(*hit_);
  while (!done()) step();
  return engine_->commit(resolved_, task_->finish());
}

Got Engine::commit(const Resolved& r, Bytes bytes) {
  stats_.generated += 1;
  Blob blob = std::make_shared<const Bytes>(std::move(bytes));
  alive_[r.key] = blob;
  hold(r, blob);
  if (r.mode == Mode::first_run && config_.cache != nullptr) {
    bool stored = false;
    try {
      stored = config_.cache->put(r.key, seal_entry(*blob));
    } catch (...) {
    }
    if (!stored) stats_.cache_failed += 1;
  }
  return Got{std::move(blob), From::generated, r};
}

Got Engine::get(std::string_view path) {
  Job job = begin(path);
  return job.finish();
}

void Engine::begin_scene() {
  for (auto it = pool_.begin(); it != pool_.end();) {
    if (it->second.pinned) { ++it; continue; }
    pooled_bytes_ -= it->second.blob->size();
    it = pool_.erase(it);
  }
}

void Engine::begin_load() {
  pool_.clear();
  alive_.clear();
  pooled_bytes_ = 0;
}

std::vector<std::string> Engine::missing_from_pack(const Pack& pack) const {
  std::vector<std::string> out;
  for (const std::string& path : ahead(Mode::build)) {
    if (!pack.find(resolve(path).key)) out.push_back(path);
  }
  return out;
}

std::vector<std::string> Engine::ahead(Mode mode) const {
  std::vector<std::string> out;
  for (const PrepareLine& line : config_.target.prepare.lines()) {
    if (!line.mode || *line.mode != mode) continue;
    const Source& source = source_of(line.selector.thing);
    // One list per argument, then the product. `each` needs a type list, and a range is listed out.
    std::vector<std::pair<std::string, std::vector<std::string>>> axes;
    bool open = false;
    for (const std::string& name : source.identity) {
      if (!line.selector.args.count(name)) open = true;
    }
    if (open) {
      if (mode == Mode::build) fail("GEN205", path_text(line.selector));
      continue;
    }
    long long total = 1;
    for (const auto& [name, wanted] : line.selector.args) {
      std::vector<std::string> values;
      long long lo = 0, hi = 0;
      if (wanted == "each") {
        if (source.types.empty()) fail("GEN205", path_text(line.selector));
        values = source.types;
      } else if (parse_range(wanted, lo, hi)) {
        if (hi - lo >= kMostListed) fail("GEN205", path_text(line.selector));
        for (long long v = lo; v <= hi; v += 1) values.push_back(std::to_string(v));
      } else values.push_back(wanted);
      total *= static_cast<long long>(values.size());
      if (total > kMostListed) fail("GEN205", path_text(line.selector));
      axes.emplace_back(name, std::move(values));
    }
    std::vector<std::size_t> at(axes.size(), 0);
    for (long long n = 0; n < total; n += 1) {
      Path p = line.selector;
      for (std::size_t a = 0; a < axes.size(); a += 1) p.args[axes[a].first] = axes[a].second[at[a]];
      out.push_back(path_text(p));
      for (std::size_t a = axes.size(); a-- > 0;) {
        at[a] += 1;
        if (at[a] < axes[a].second.size()) break;
        at[a] = 0;
      }
    }
  }
  return out;
}

json::Value Engine::report() const {
  json::Array pool;
  for (const auto& [key, held] : pool_) {
    pool.emplace_back(json::Object{{"key", key}, {"path", held.path}, {"bytes", static_cast<double>(held.blob->size())}, {"pinned", held.pinned}});
  }
  return json::Object{
      {"target", config_.target.id},
      {"mode", std::string(mode_name(config_.target.generate))},
      {"engine", config_.engine_digest},
      {"generated", static_cast<double>(stats_.generated)},
      {"poolHits", static_cast<double>(stats_.pool)},
      {"cacheHits", static_cast<double>(stats_.cache)},
      {"packHits", static_cast<double>(stats_.pack)},
      {"cacheBad", static_cast<double>(stats_.cache_bad)},
      {"cacheFailed", static_cast<double>(stats_.cache_failed)},
      {"unprepared", static_cast<double>(stats_.unprepared)},
      {"evicted", static_cast<double>(stats_.evicted)},
      {"poolBytes", static_cast<double>(pooled_bytes_)},
      {"pool", std::move(pool)},
  };
}

Loader::Loader(Engine& engine, std::vector<std::string> paths) : engine_(engine), paths_(std::move(paths)) {}

bool Loader::step(int slices) {
  for (int i = 0; i < slices; i += 1) {
    if (at_ >= paths_.size()) return false;
    if (!job_) job_ = engine_.begin(paths_[at_]);
    if (!job_->done()) job_->step();
    if (job_->done()) {
      job_->finish();
      job_.reset();
      at_ += 1;
    }
  }
  return at_ < paths_.size();
}

double Loader::progress() const {
  if (paths_.empty()) return 1;
  const double partial = job_ ? job_->progress() : 0;
  return (static_cast<double>(at_) + partial) / static_cast<double>(paths_.size());
}

}  // namespace keel::generate
