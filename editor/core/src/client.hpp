// Blocking keel-editor@1 client, shared by the CLI and the tests. [private]
#pragma once
#include "json.hpp"
#include "platform.hpp"
#include <deque>
#include <stdexcept>
#include <string>

struct RpcError : std::runtime_error {
  std::string code;
  RpcError(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

struct CoreInfo { int port = 0; std::string token; int pid = 0; std::string protocol; };
/** Reads .keel/local/core.json. Throws RpcError("no_core") when it's missing or unreadable. */
CoreInfo readCoreInfo(const std::filesystem::path& project);

class Client {
public:
  Client() = default;
  ~Client();
  Client(const Client&) = delete;
  /** Connects and sends session.hello. Returns its result. */
  Json connect(int port, const std::string& token, const std::string& actor, const std::string& client);
  Json call(const std::string& method, Json params = Json(Json::Object{}));
  /** Next notification, or false if none arrives in time. */
  bool nextEvent(Json& out, int timeoutMs);
  /** Sends raw bytes and reads one line, for tests of bad input. Returns false if the connection closed first. */
  bool raw(const std::string& line, Json& reply);
  bool dial(int port);
  void close();

private:
  bool readLine(std::string& out, int timeoutMs);
  void sendAll(const std::string& s);
  plat::Sock s_ = plat::badSock;
  std::string in_;
  std::deque<Json> events_;
  int64_t nextId_ = 1;
};
