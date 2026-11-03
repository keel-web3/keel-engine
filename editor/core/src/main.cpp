// keel-core: the server for one open project. [private]
#include "engine.hpp"
#include "platform.hpp"
#include "server.hpp"
#include <atomic>
#include <cstdio>

namespace fs = std::filesystem;

static std::atomic<bool> stopFlag{false};
static void requestStop() { stopFlag = true; }

static std::string hexToken() {
  unsigned char b[32];
  plat::randomBytes(b, sizeof b);
  static const char hex[] = "0123456789abcdef";
  std::string s;
  for (unsigned char c : b) { s += hex[c >> 4]; s += hex[c & 15]; }
  return s;
}

// Claims core.json. A file naming a live process refuses; one naming a dead process is taken over.
static bool claim(const fs::path& file, const std::string& body) {
  for (int tries = 0; tries < 5; tries++) {
    if (plat::writePrivateNoReplace(file, body)) return true;
    std::string text;
    Json j;
    int pid = 0;
    if (readFile(file, text) && Json::parse(text, j))
      if (auto p = j.find("pid"); p && p->isInt()) pid = int(p->asInt());
    if (pid && pid != plat::currentPid() && plat::pidAlive(pid)) {
      fprintf(stderr, "keel-core: Core is already running for this project (pid %d). "
                      "If that pid isn't Core, delete %s.\n", pid, plat::toUtf8(file).c_str());
      return false;
    }
    std::error_code ec;
    fs::remove(file, ec);
  }
  fprintf(stderr, "keel-core: can't claim %s\n", plat::toUtf8(file).c_str());
  return false;
}

int main(int argc, char** argv) {
  auto args = plat::utf8Args(argc, argv);
  std::string dir;
  for (size_t i = 1; i < args.size(); i++) {
    if (args[i] == "--project" && i + 1 < args.size()) dir = args[++i];
    else { dir.clear(); break; }
  }
  if (dir.empty()) {
    fprintf(stderr, "usage: keel-core --project <dir>\n");
    return 2;
  }
  std::error_code ec;
  fs::path project = fs::weakly_canonical(fs::absolute(plat::fromUtf8(dir)), ec);
  if (ec || !fs::is_directory(project)) {
    fprintf(stderr, "keel-core: no such folder: %s\n", dir.c_str());
    return 2;
  }

  plat::netInit();
  plat::onStop(requestStop);
  try {
    fs::path local = project / ".keel" / "local", coreFile = local / "core.json";
    fs::create_directories(local);
    plat::makePrivateDir(local);

    // Listen before claiming and load after: a client that reads core.json connects and waits in the backlog.
    int port = 0;
    plat::Sock listener = plat::listenLoopback(port);
    std::string token = hexToken();
    Json info;
    info["port"] = port;
    info["token"] = token;
    info["pid"] = plat::currentPid();
    info["protocol"] = "keel-editor@1";
    if (!claim(coreFile, info.pretty() + "\n")) { plat::closeSock(listener); return 3; }

    int code = 0;
    try {
      Engine engine(project);
      engine.open();
      fprintf(stderr, "keel-core: %s on 127.0.0.1:%d, head %lld\n", plat::toUtf8(project).c_str(), port, (long long)engine.head());
      Server server(engine, listener, token);
      server.run(stopFlag);
      engine.close();
    } catch (const std::exception& e) {
      fprintf(stderr, "keel-core: %s\n", e.what());
      code = 1;
    }
    plat::closeSock(listener);
    fs::remove(coreFile, ec);
    return code;
  } catch (const std::exception& e) {
    fprintf(stderr, "keel-core: %s\n", e.what());
    return 1;
  }
}
