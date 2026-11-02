// Blocking keel-editor@1 client. [private]
#include "client.hpp"
#include "engine.hpp"
#include <chrono>

CoreInfo readCoreInfo(const std::filesystem::path& project) {
  std::string text;
  if (!readFile(project / ".keel" / "local" / "core.json", text)) throw RpcError("no_core", "Core isn't running here");
  Json j;
  if (!Json::parse(text, j) || !j.find("port") || !j.find("token") || !j.find("port")->isInt() || !j.find("token")->isString())
    throw RpcError("no_core", "core.json is damaged");
  CoreInfo c;
  c.port = int(j.find("port")->asInt());
  c.token = j.find("token")->asString();
  if (auto p = j.find("pid"); p && p->isInt()) c.pid = int(p->asInt());
  if (auto p = j.find("protocol"); p && p->isString()) c.protocol = p->asString();
  return c;
}

Client::~Client() { close(); }

void Client::close() {
  if (s_ != plat::badSock) plat::closeSock(s_);
  s_ = plat::badSock;
}

bool Client::dial(int port) {
  plat::netInit();
  s_ = plat::dialLoopback(port);
  return s_ != plat::badSock;
}

Json Client::connect(int port, const std::string& token, const std::string& actor, const std::string& client) {
  if (!dial(port)) throw RpcError("no_core", "can't reach Core on port " + std::to_string(port));
  Json p;
  p["token"] = token;
  p["actor"] = actor;
  p["client"] = client;
  return call("session.hello", std::move(p));
}

void Client::sendAll(const std::string& s) {
  size_t done = 0;
  while (done < s.size()) {
    long r = plat::sendSome(s_, s.data() + done, s.size() - done);
    if (r < 0) throw RpcError("closed", "connection to Core closed");
    done += size_t(r);
  }
}

bool Client::readLine(std::string& out, int timeoutMs) {
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  for (;;) {
    size_t nl = in_.find('\n');
    if (nl != std::string::npos) {
      out = in_.substr(0, nl);
      in_.erase(0, nl + 1);
      return true;
    }
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
    if (left <= 0) return false;
    std::vector<plat::PollItem> items{{s_, false}};
    plat::pollSocks(items, int(left));
    if (!items[0].readable && !items[0].dead) continue;
    char buf[65536];
    long n = plat::recvSome(s_, buf, sizeof buf);
    if (n <= 0) throw RpcError("closed", "connection to Core closed");
    in_.append(buf, size_t(n));
  }
}

Json Client::call(const std::string& method, Json params) {
  int64_t id = nextId_++;
  Json req;
  req["jsonrpc"] = "2.0";
  req["id"] = id;
  req["method"] = method;
  req["params"] = std::move(params);
  sendAll(req.dump() + "\n");
  for (;;) {
    std::string line;
    if (!readLine(line, 60000)) throw RpcError("timeout", "Core didn't answer " + method);
    Json m;
    if (!Json::parse(line, m)) throw RpcError("bad_reply", "Core sent bad JSON");
    auto rid = m.find("id");
    if (!rid) { events_.push_back(std::move(m)); continue; }
    if (auto e = m.find("error")) {
      std::string code = "error", msg = "error";
      if (auto d = e->find("data"); d && d->find("code")) code = d->find("code")->asString();
      if (auto t = e->find("message")) msg = t->asString();
      throw RpcError(code, msg);
    }
    auto r = m.find("result");
    return r ? *r : Json();
  }
}

bool Client::nextEvent(Json& out, int timeoutMs) {
  if (events_.empty()) {
    std::string line;
    if (!readLine(line, timeoutMs) || !Json::parse(line, out)) return false;
    return true;
  }
  out = std::move(events_.front());
  events_.pop_front();
  return true;
}

bool Client::raw(const std::string& line, Json& reply) {
  try {
    sendAll(line);
    std::string got;
    return readLine(got, 5000) && Json::parse(got, reply);
  } catch (const RpcError&) { return false; }
}
