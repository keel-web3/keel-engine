// keel-editor@1 over local TCP. One thread and a poll loop, so calls and events have one order. [private]
#pragma once
#include "engine.hpp"
#include "fastdata.hpp"
#include "platform.hpp"
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

class Server {
public:
  Server(Engine& engine, plat::Sock listener, std::string token) : e_(engine), listener_(listener), token_(std::move(token)) {}
  void run(std::atomic<bool>& stop);

private:
  struct Conn {
    plat::Sock s;
    uint64_t id;
    std::string in, out;
    size_t sent = 0;
    bool hello = false, closing = false, dead = false;
    std::string actor, client;
    int64_t since;
  };

  void onLine(Conn& c, const std::string& line);
  Json dispatch(Conn& c, const std::string& method, const Json& params);
  void broadcast(const char* method, Json params);
  void publishOps(const std::vector<Op>& ops, const std::string& by);
  void flushOut(Conn& c);
  void sendReply(Conn& c, const Json& id, Json result);
  void sendError(Conn& c, const Json& id, int code, const std::string& tag, const std::string& message);
  std::filesystem::path tableFile(const std::string& name);

  Engine& e_;
  plat::Sock listener_;
  std::string token_;
  std::vector<std::unique_ptr<Conn>> conns_;
  uint64_t nextConn_ = 1;
  bool shutdown_ = false;
  int64_t started_ = Engine::nowMs();
  std::map<std::string, std::unique_ptr<RingWriter>> rings_;
};
