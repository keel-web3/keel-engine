// keel-editor@1 calls and events. [private]
#include "server.hpp"
#include <algorithm>
#include <cstdio>

namespace fs = std::filesystem;

static const size_t kMaxLine = 64 << 20, kMaxBacklog = 256 << 20;
static const int64_t kHelloMs = 10000;
static const int kWireDepth = 256; // stays well inside scene.json's own limit once placed at any path

static std::string str(const Json& p, const char* key, bool required = true) {
  auto v = p.find(key);
  if (v && v->isString()) return v->asString();
  if (!required && (!v || v->isNull())) return {};
  throw CoreError("bad_params", std::string("needs a string '") + key + "'");
}

static int64_t integer(const Json& p, const char* key, int64_t fallback) {
  auto v = p.find(key);
  if (!v || v->isNull()) return fallback;
  if (!v->isInt()) throw CoreError("bad_params", std::string("needs an integer '") + key + "'");
  return v->asInt();
}

static Json ids(const std::vector<int64_t>& v) {
  Json::Array a(v.begin(), v.end());
  return Json(std::move(a));
}

static bool sameToken(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  unsigned char diff = 0;
  for (size_t i = 0; i < a.size(); i++) diff |= (unsigned char)(a[i] ^ b[i]);
  return diff == 0;
}

void Server::flushOut(Conn& c) {
  while (c.sent < c.out.size()) {
    long n = plat::sendSome(c.s, c.out.data() + c.sent, c.out.size() - c.sent);
    if (n == -2) { c.dead = true; return; }
    if (n <= 0) break;
    c.sent += size_t(n);
  }
  if (c.sent == c.out.size()) { c.out.clear(); c.sent = 0; }
  else if (c.out.size() - c.sent > kMaxBacklog) c.dead = true; // a stuck client must not hold Core's memory
}

void Server::sendReply(Conn& c, const Json& id, Json result) {
  Json m;
  m["jsonrpc"] = "2.0";
  m["id"] = id;
  m["result"] = std::move(result);
  c.out += m.dump() + "\n";
}

void Server::sendError(Conn& c, const Json& id, int code, const std::string& tag, const std::string& message) {
  Json m, data;
  data["code"] = tag;
  m["jsonrpc"] = "2.0";
  m["id"] = id;
  m["error"]["code"] = code;
  m["error"]["message"] = message;
  m["error"]["data"] = std::move(data);
  c.out += m.dump() + "\n";
}

void Server::broadcast(const char* method, Json params) {
  Json m;
  m["jsonrpc"] = "2.0";
  m["method"] = method;
  m["params"] = std::move(params);
  std::string line = m.dump() + "\n";
  for (auto& c : conns_)
    if (c->hello) c->out += line;
}

void Server::publishOps(const std::vector<Op>& ops, const std::string& by) {
  for (auto& o : ops) {
    Json p;
    p["op"] = o.toJson();
    p["by"] = by;
    broadcast("op.applied", std::move(p));
    auto ring = rings_.find("test");
    if (ring != rings_.end()) {
      struct { int64_t id; double at; } slot{o.id, double(o.at)};
      ring->second->push(&slot, sizeof slot);
    }
  }
}

fs::path Server::tableFile(const std::string& name) {
  if (!safeName(name)) throw CoreError("bad_name", "bad table name");
  fs::path dir = e_.localDir() / "tables", file = dir / plat::fromUtf8(name + ".table");
  if (name == "test" && !fs::exists(file)) {
    fs::create_directories(dir);
    const int n = 1000;
    std::vector<int64_t> id(n);
    std::vector<double> x(n);
    std::vector<int32_t> hp(n);
    std::vector<std::string> label(n);
    for (int i = 0; i < n; i++) {
      id[size_t(i)] = i;
      x[size_t(i)] = i * 0.5;
      hp[size_t(i)] = 100 - i % 100;
      label[size_t(i)] = (i % 2 ? "bolt-" : "pirate-") + std::to_string(i);
    }
    TableWriter t(n);
    t.addI64("id", id);
    t.addF64("x", x);
    t.addI32("hp", hp);
    t.addUtf8("label", label);
    t.write(file);
  }
  if (!fs::exists(file)) throw CoreError("no_table", "no table named '" + name + "'");
  return file;
}

static fs::path layoutFile(Engine& e, const std::string& name) {
  if (!safeName(name)) throw CoreError("bad_name", "bad layout name");
  return e.project() / ".keel" / "layouts" / plat::fromUtf8(name + ".json");
}

static Json readJsonFile(const fs::path& p, const char* missing) {
  std::string text, err;
  if (!readFile(p, text)) throw CoreError(missing, plat::toUtf8(p.filename()) + " doesn't exist");
  Json j;
  if (!Json::parse(text, j, &err)) throw CoreError("bad_file", plat::toUtf8(p.filename()) + ": " + err);
  return j;
}

Json Server::dispatch(Conn& c, const std::string& m, const Json& p) {
  Json r;
  if (m == "state.get") {
    return e_.get(str(p, "path", false));
  }
  if (m == "state.digest") {
    r["head"] = e_.head();
    r["digest"] = e_.digest();
    return r;
  }
  if (m == "op.set") {
    auto v = p.find("value");
    if (!v) throw CoreError("bad_params", "needs 'value'");
    Op o = e_.set(str(p, "path"), *v, c.actor, integer(p, "group", 0), c.id);
    publishOps({o}, c.actor);
    r["op"] = o.toJson();
    return r;
  }
  if (m == "op.delete") {
    Op o = e_.erase(str(p, "path"), c.actor, integer(p, "group", 0), c.id);
    publishOps({o}, c.actor);
    r["op"] = o.toJson();
    return r;
  }
  if (m == "op.group.begin") {
    r["group"] = e_.groupBegin(str(p, "label", false), c.actor, c.id);
    return r;
  }
  if (m == "op.group.end") {
    r["count"] = e_.groupEnd(integer(p, "group", 0), c.actor, c.id);
    return r;
  }
  if (m == "history.undo" || m == "history.redo") {
    bool undo = m == "history.undo";
    std::string actor = str(p, "actor", false);
    if (actor.empty()) actor = c.actor;
    int64_t before = e_.head();
    HistoryResult h = undo ? e_.undo(actor) : e_.redo(actor);
    publishOps(h.ops, c.actor);
    if (e_.head() != before) {
      Json ev;
      ev["head"] = e_.head();
      broadcast("history.moved", std::move(ev));
    }
    r[undo ? "undone" : "redone"] = ids(h.done);
    r["conflicts"] = ids(h.conflicts);
    r["head"] = e_.head();
    return r;
  }
  if (m == "history.list") {
    int64_t limit = integer(p, "limit", 100);
    if (limit < 0) throw CoreError("bad_params", "limit can't be negative");
    Json::Array a;
    for (auto o : e_.history(limit, integer(p, "before", 0))) a.push_back(o->toJson());
    r["ops"] = Json(std::move(a));
    return r;
  }
  if (m == "history.heads") {
    r["head"] = e_.head();
    r["heads"] = ids(e_.heads());
    return r;
  }
  if (m == "labels.get" || m == "labels.set") {
    fs::path file = e_.project() / ".keel" / "labels.json";
    Json labels = fs::exists(file) ? readJsonFile(file, "bad_file") : Json(Json::Object{});
    if (!labels.isObject()) throw CoreError("bad_file", "labels.json isn't an object");
    if (m == "labels.set") {
      std::string key = str(p, "key"), text = str(p, "text");
      if (key.empty()) throw CoreError("bad_params", "key can't be empty");
      if (text.empty()) labels.asObject().erase(key); // an empty name puts the default back
      else labels[key] = text;
      fs::create_directories(file.parent_path());
      atomicWrite(file, labels.pretty() + "\n");
      broadcast("labels.changed", Json(Json::Object{}));
    }
    r["labels"] = std::move(labels);
    return r;
  }
  if (m == "layout.list") {
    fs::path dir = e_.project() / ".keel" / "layouts";
    std::vector<std::string> names;
    std::error_code ec;
    for (auto& f : fs::directory_iterator(dir, ec))
      if (f.path().extension() == ".json") names.push_back(plat::toUtf8(f.path().stem()));
    std::sort(names.begin(), names.end());
    Json::Array a(names.begin(), names.end());
    r["names"] = Json(std::move(a));
    return r;
  }
  if (m == "layout.get") {
    std::string name = str(p, "name");
    r["name"] = name;
    r["layout"] = readJsonFile(layoutFile(e_, name), "no_layout");
    return r;
  }
  if (m == "layout.save") {
    std::string name = str(p, "name");
    auto v = p.find("layout");
    if (!v) throw CoreError("bad_params", "needs 'layout'");
    fs::path file = layoutFile(e_, name);
    fs::create_directories(file.parent_path());
    atomicWrite(file, v->pretty() + "\n");
    Json ev;
    ev["name"] = name;
    broadcast("layout.changed", std::move(ev));
    r["name"] = name;
    return r;
  }
  if (m == "layout.delete") {
    std::string name = str(p, "name");
    std::error_code ec;
    if (!fs::remove(layoutFile(e_, name), ec)) throw CoreError("no_layout", "no layout named '" + name + "'");
    Json ev;
    ev["name"] = name;
    broadcast("layout.changed", std::move(ev));
    r["name"] = name;
    return r;
  }
  if (m == "table.open") {
    fs::path file = tableFile(str(p, "name"));
    Json h = readTableHeader(file);
    r["file"] = plat::toUtf8(file);
    r["schema"] = *h.find("columns");
    r["rows"] = *h.find("rows");
    return r;
  }
  if (m == "table.page") {
    int64_t from = integer(p, "from", 0), count = integer(p, "count", 100);
    if (from < 0 || count < 0 || count > 1000000) throw CoreError("bad_params", "bad row range");
    r["rows"] = readTableRows(tableFile(str(p, "name")), from, count);
    return r;
  }
  if (m == "ring.open") {
    std::string name = str(p, "name");
    if (name != "test") throw CoreError("no_ring", "no ring named '" + name + "'");
    auto& ring = rings_[name];
    fs::path dir = e_.localDir() / "rings", file = dir / plat::fromUtf8(name + ".ring");
    if (!ring) {
      fs::create_directories(dir);
      ring = std::make_unique<RingWriter>(file, 1024, 32);
    }
    r["file"] = plat::toUtf8(file);
    r["capacity"] = int64_t(ring->capacity());
    r["stride"] = int64_t(ring->stride());
    return r;
  }
  if (m == "core.stats") {
    r["ops"] = int64_t(e_.opCount());
    r["memory"] = int64_t(plat::rssBytes());
    r["uptime"] = double(Engine::nowMs() - started_) / 1000.0;
    return r;
  }
  if (m == "core.shutdown") {
    shutdown_ = true;
    r["ok"] = true;
    return r;
  }
  throw CoreError("no_method", "no method " + m);
}

void Server::onLine(Conn& c, const std::string& line) {
  Json req, nullId;
  std::string err;
  if (!Json::parse(line, req, &err, kWireDepth)) {
    if (!c.hello) c.closing = true;
    sendError(c, nullId, -32700, "bad_json", err);
    return;
  }
  auto idp = req.find("id");
  Json id = idp ? *idp : Json();
  bool isCall = idp != nullptr;
  auto mp = req.find("method");
  if (!req.isObject() || !mp || !mp->isString() || (isCall && !id.isNumber() && !id.isString() && !id.isNull())) {
    if (!c.hello) c.closing = true;
    sendError(c, id, -32600, "bad_request", "not a JSON-RPC request");
    return;
  }
  const std::string& method = mp->asString();
  Json noParams = Json(Json::Object{});
  auto pp = req.find("params");
  const Json& params = pp ? *pp : noParams;

  if (!c.hello) {
    // The one call allowed before hello; anything else, or a wrong token, ends the connection.
    c.closing = true;
    if (method != "session.hello") { sendError(c, id, -32001, "hello_required", "the first call must be session.hello"); return; }
    try {
      if (!sameToken(str(params, "token"), token_)) { sendError(c, id, -32001, "bad_token", "wrong token"); return; }
      c.actor = str(params, "actor");
      if (c.actor.empty()) throw CoreError("bad_params", "actor can't be empty");
      c.client = str(params, "client", false);
    } catch (const CoreError& e) {
      sendError(c, id, -32602, e.code, e.what());
      return;
    }
    c.closing = false;
    c.hello = true;
    Json r;
    r["protocol"] = "keel-editor@1";
    r["project"] = plat::toUtf8(e_.project());
    r["head"] = e_.head();
    sendReply(c, id, std::move(r));
    return;
  }

  try {
    if (!params.isObject()) throw CoreError("bad_params", "params must be an object");
    if (method == "session.hello") throw CoreError("bad_request", "already said hello");
    Json r = dispatch(c, method, params);
    if (isCall) sendReply(c, id, std::move(r));
  } catch (const CoreError& e) {
    int code = e.code == "no_method" ? -32601 : e.code == "bad_params" ? -32602 : -32000;
    if (isCall) sendError(c, id, code, e.code, e.what());
  } catch (const std::exception& e) {
    if (isCall) sendError(c, id, -32603, "internal", e.what());
  }
}

void Server::run(std::atomic<bool>& stop) {
  while (!stop && !shutdown_) {
    std::vector<plat::PollItem> items;
    items.push_back({listener_, false});
    for (auto& c : conns_) items.push_back({c->s, !c->out.empty()});
    int64_t now = Engine::nowMs(), due = e_.sceneDue();
    int wait = due ? int(std::clamp<int64_t>(due - now, 0, 200)) : 200; // the cap also picks up stop requests
    plat::pollSocks(items, wait);

    if (items[0].readable)
      for (;;) {
        plat::Sock s = plat::acceptClient(listener_);
        if (s == plat::badSock) break;
        auto c = std::make_unique<Conn>();
        c->s = s;
        c->id = nextConn_++;
        c->since = Engine::nowMs();
        conns_.push_back(std::move(c));
      }

    size_t n = items.size() - 1; // connections accepted above weren't polled
    for (size_t i = 0; i < n; i++) {
      Conn& c = *conns_[i];
      auto& it = items[i + 1];
      if (it.dead && !it.readable) c.dead = true;
      if (it.readable && !c.closing) {
        char buf[65536];
        long got = plat::recvSome(c.s, buf, sizeof buf);
        if (got == 0 || got == -2) c.dead = true;
        else if (got > 0) c.in.append(buf, size_t(got));
        size_t b = 0, nl;
        while (!c.closing && (nl = c.in.find('\n', b)) != std::string::npos) {
          onLine(c, c.in.substr(b, nl - b));
          b = nl + 1;
        }
        if (b) c.in.erase(0, b);
        if (c.in.size() > kMaxLine) c.dead = true;
      }
    }

    now = Engine::nowMs();
    for (auto& c : conns_) {
      if (!c->hello && now - c->since > kHelloMs) c->closing = true;
      if (!c->out.empty()) flushOut(*c);
      if (c->closing && c->out.empty()) c->dead = true;
    }
    for (size_t i = conns_.size(); i-- > 0;)
      if (conns_[i]->dead) {
        e_.dropSessionGroups(conns_[i]->id);
        plat::closeSock(conns_[i]->s);
        conns_.erase(conns_.begin() + long(i));
      }
    if (e_.sceneDue() && e_.sceneDue() <= Engine::nowMs()) {
      try { e_.flushScene(); }
      catch (const std::exception& e) { fprintf(stderr, "keel-core: %s\n", e.what()); } // the log still has it all
    }
  }
  // Give replies a moment to leave, then close.
  int64_t end = Engine::nowMs() + 500;
  for (auto& c : conns_) {
    while (!c->out.empty() && !c->dead && Engine::nowMs() < end) {
      flushOut(*c);
      if (c->out.empty()) break;
      std::vector<plat::PollItem> items{{c->s, true}};
      plat::pollSocks(items, 20);
    }
    plat::closeSock(c->s);
  }
  conns_.clear();
}
