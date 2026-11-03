// Everything that differs between Mac/Linux and Windows: sockets, file modes, process checks. [private]
// System headers stay in platform_posix.cpp and platform_win.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace plat {
namespace fs = std::filesystem;

// Paths and argv are UTF-8 inside Core, whatever the platform uses outside it.
fs::path fromUtf8(const std::string& s);
std::string toUtf8(const fs::path& p);
std::vector<std::string> utf8Args(int argc, char** argv);

using Sock = uintptr_t;
extern const Sock badSock;
struct PollItem {
  Sock s;
  bool wantWrite;
  bool readable = false, writable = false, dead = false;
};
void netInit();
Sock listenLoopback(int& port);   // binds 127.0.0.1 on a free port; port comes back filled in
Sock acceptClient(Sock listener); // non-blocking; badSock when nothing is waiting
Sock dialLoopback(int port);      // blocking socket
void setNonblock(Sock s);
void closeSock(Sock s);
long sendSome(Sock s, const char* p, size_t n); // bytes, -1 would block, -2 dead
long recvSome(Sock s, char* p, size_t n);       // bytes, 0 closed, -1 would block, -2 dead
void pollSocks(std::vector<PollItem>& items, int timeoutMs);

int currentPid();
bool pidAlive(int pid);
void randomBytes(void* p, size_t n);
uint64_t rssBytes();

/** Writes a file only this user can read. Returns false if `path` already exists; the content appears all at once. */
bool writePrivateNoReplace(const fs::path& path, const std::string& data);
/** Restricts a directory to this user where the platform has modes. */
void makePrivateDir(const fs::path& path);
FILE* openFile(const fs::path& path, const char* mode);
void syncFile(FILE* f); // flushes C buffers, then the OS
void binaryStdout();    // no CRLF rewriting, so output is the same everywhere

struct Mapping {
  void* data = nullptr;
  size_t size = 0;
  uintptr_t file = 0, map = 0;
};
Mapping mapFile(const fs::path& path, size_t size); // creates or resizes, shared read/write
void unmapFile(Mapping& m);

/** Calls `fn` on Ctrl+C or a terminate request. `fn` must only set a flag. */
void onStop(void (*fn)());

// Child processes, for the tests.
struct Proc { intptr_t handle = 0; };
Proc spawn(const std::vector<std::string>& argv, const fs::path& stdoutFile);
bool waitProc(Proc& p, int timeoutMs, int& exitCode);
void killProc(Proc& p); // abrupt, like a crash
} // namespace plat
