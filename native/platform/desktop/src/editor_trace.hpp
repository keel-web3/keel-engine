// The editor's Flow trace on the link (E5, keel-flow-trace@1): what a play build's rules, ons and actions ran, the values on
// the edges of its logic graph (`molten graph`'s ids) and the events that fired, a sample a tick, while the game plays on.
// compiler/docs/flow-trace.md is the contract; the play build's recorder is molten_trace.hpp, and this is the host's side:
//   trace on [JSON]    subscribe: {"samples", "rows", "values", "events", "reads"} bound what's kept (each has a default and a
//                      hard limit). Replies `trace {"reply": "on", "subscription": N, "graph": {...}, "limits": {...}}`
//   trace poll [JSON]  the samples since the last poll, oldest first: {"max": 60} at most, and "app", "world" and
//                      "subscription" if given must be this App's, else it's refused as stale
//   trace off          unsubscribe
//   trace              where it stands
// Every reply is one line, `trace {...}`, with "schema", "reply", "ok", "app" (this run of the App), "world" (which world
// it plays: a fresh start, a state or a held state makes a new one), "subscription", "frame" (the ticks played, as the frame
// header's tick), "tick" (the world's own tick) and "paused". A new world or the App's exit ends a subscription with an
// unasked `trace {"reply": "ended", ...}` line naming the old world: no sample of it is given after. Observing never pauses,
// steps, records or changes the game: the trace only reads it.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sstream>
#include <string>

extern "C" const char* keel_trace_graph();
extern "C" int keel_trace_start(const char* options, long long frame, long long tick, const char** said);
extern "C" void keel_trace_stop();
extern "C" const char* keel_trace_take(int most);

namespace keel_editor {

class Trace {
 public:
  Trace() {
    std::random_device random;
    char id[40];
    std::snprintf(id, sizeof id, "%08x%08x%08x%08x", random(), random(), random(), random());
    app_ = id;
  }
  const std::string& app() const { return app_; }
  long long world() const { return world_; }
  bool subscribed() const { return subscription_ > 0; }

  // One `trace` line, the rest after the word: its reply.
  std::string line(const std::string& rest, long long frame, long long tick, bool paused) {
    std::istringstream words(rest);
    std::string op;
    words >> op;
    std::string json;
    std::getline(words >> std::ws, json);
    while (!json.empty() && (json.back() == ' ' || json.back() == '\r')) json.pop_back();
    if (op.empty()) return head("status", true, frame, tick, paused) + ",\"supported\":" + (*keel_trace_graph() != 0 ? "true" : "false") + "}";
    if (op == "on") {
      if (*keel_trace_graph() == 0) return refuse("on", "this build has no Flow trace: build it with molten build --play", frame, tick, paused);
      const long long ended = subscription_;
      const char* said = "";
      if (keel_trace_start(json.c_str(), frame, tick, &said) == 0) {
        // The old subscription, if any, goes on as it was.
        return refuse("on", said, frame, tick, paused);
      }
      subscription_ = ++subscriptions_;
      return head("on", true, frame, tick, paused) + ",\"graph\":" + keel_trace_graph() + ",\"limits\":" + said + ",\"endedSubscription\":" + (ended > 0 ? std::to_string(ended) : "null") + "}";
    }
    if (op == "off") {
      if (subscription_ == 0) return refuse("off", "there's no subscription", frame, tick, paused);
      keel_trace_stop();
      const std::string reply = head("off", true, frame, tick, paused) + ",\"ended\":\"unsubscribed\"}";
      subscription_ = 0;
      return reply;
    }
    if (op == "poll") {
      if (subscription_ == 0) return refuse("poll", "there's no subscription: trace on first", frame, tick, paused);
      long long most = 60;
      if (!json.empty()) {
        std::string why;
        const std::string app = field(json, "app"), world = field(json, "world"), sub = field(json, "subscription"), max = field(json, "max");
        if (json.front() != '{' || json.back() != '}') why = "the poll's options aren't a JSON object";
        else if (!app.empty() && app != "\"" + app_ + "\"") why = "stale: that's another run of the App, this is " + app_;
        else if (!world.empty() && world != std::to_string(world_)) why = "stale: world " + world + " was replaced; this is world " + std::to_string(world_);
        else if (!sub.empty() && sub != std::to_string(subscription_)) why = "stale: subscription " + sub + " ended; this is subscription " + std::to_string(subscription_);
        else if (!max.empty() && (max.find_first_not_of("0123456789") != std::string::npos || std::atoll(max.c_str()) < 1 || std::atoll(max.c_str()) > 3600)) why = "max is a whole number from 1 to 3600";
        if (!why.empty()) return refuse("poll", why, frame, tick, paused);
        if (!max.empty()) most = std::atoll(max.c_str());
      }
      const std::string taken = keel_trace_take(int(most));
      return head("poll", true, frame, tick, paused) + "," + taken.substr(1);
    }
    return refuse(op.c_str(), "trace takes on, poll, off, or nothing", frame, tick, paused);
  }

  // A new world (a fresh start, a state loaded, a held state put back): a subscription ends, and replies name the new one.
  // The line to print, or "".
  std::string replaced(const std::string& why, long long frame, long long tick, bool paused) {
    std::string out;
    if (subscription_ > 0) {
      keel_trace_stop();
      out = head("ended", true, frame, tick, paused) + ",\"ended\":" + quote("replaced: " + why) + ",\"newWorld\":" + std::to_string(world_ + 1) + "}";
      subscription_ = 0;
    }
    world_ += 1;
    return out;
  }
  // The App stops: the subscription ends with it.
  std::string exit(long long frame, long long tick, bool paused) {
    if (subscription_ == 0) return "";
    keel_trace_stop();
    const std::string out = head("ended", true, frame, tick, paused) + ",\"ended\":\"exit\"}";
    subscription_ = 0;
    return out;
  }

 private:
  static std::string quote(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
      if (c == '"' || c == '\\') out += '\\', out += char(c);
      else if (c < 0x20) {
        char b[8];
        std::snprintf(b, sizeof b, "\\u%04x", c);
        out += b;
      } else out += char(c);
    }
    return out + "\"";
  }
  // A top-level field's value as written: a number, or a string with its quotes. Enough for a poll's few fields.
  static std::string field(const std::string& json, const std::string& name) {
    const std::string key = "\"" + name + "\"";
    std::size_t at = json.find(key);
    if (at == std::string::npos) return "";
    at = json.find(':', at + key.size());
    if (at == std::string::npos) return "";
    at = json.find_first_not_of(" \t", at + 1);
    if (at == std::string::npos) return "";
    std::size_t end = at;
    if (json[at] == '"') {
      end = json.find('"', at + 1);
      return end == std::string::npos ? "" : json.substr(at, end - at + 1);
    }
    while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ' ') end += 1;
    return json.substr(at, end - at);
  }
  std::string head(const char* reply, bool ok, long long frame, long long tick, bool paused) const {
    return std::string("trace {\"schema\":\"keel-flow-trace@1\",\"reply\":\"") + reply + "\",\"ok\":" + (ok ? "true" : "false") + ",\"app\":\"" + app_ + "\",\"world\":" + std::to_string(world_) +
           ",\"subscription\":" + (subscription_ > 0 ? std::to_string(subscription_) : "null") + ",\"frame\":" + std::to_string(frame) + ",\"tick\":" + std::to_string(tick) +
           ",\"paused\":" + (paused ? "true" : "false");
  }
  std::string refuse(const char* reply, const std::string& why, long long frame, long long tick, bool paused) const {
    return head(reply, false, frame, tick, paused) + ",\"why\":" + quote(why) + "}";
  }

  std::string app_;
  long long world_ = 1, subscription_ = 0, subscriptions_ = 0;
};

}  // namespace keel_editor
