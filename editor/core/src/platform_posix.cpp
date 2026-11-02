// Mac and Linux side of platform.hpp. [private]
#include "platform.hpp"
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <spawn.h>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <stdlib.h>
#endif

extern char** environ;

namespace plat {
const Sock badSock = Sock(-1);

fs::path fromUtf8(const std::string& s) { return fs::path(s); }
std::string toUtf8(const fs::path& p) { return p.string(); }
std::vector<std::string> utf8Args(int argc, char** argv) { return {argv, argv + argc}; }

void netInit() { signal(SIGPIPE, SIG_IGN); }

static void noDelay(int s) {
  int one = 1;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

void setNonblock(Sock s) { fcntl(int(s), F_SETFL, fcntl(int(s), F_GETFL) | O_NONBLOCK); }

static sockaddr_in loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(uint16_t(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

Sock listenLoopback(int& port) {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) throw std::runtime_error("socket failed");
  sockaddr_in a = loopback(0);
  socklen_t len = sizeof a;
  if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, 64) != 0 || getsockname(s, (sockaddr*)&a, &len) != 0) {
    close(s);
    throw std::runtime_error("can't listen on 127.0.0.1");
  }
  port = ntohs(a.sin_port);
  setNonblock(Sock(s));
  return Sock(s);
}

Sock acceptClient(Sock l) {
  int s = accept(int(l), nullptr, nullptr);
  if (s < 0) return badSock;
  fcntl(s, F_SETFD, FD_CLOEXEC);
  setNonblock(Sock(s));
  noDelay(s);
  return Sock(s);
}

Sock dialLoopback(int port) {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return badSock;
  sockaddr_in a = loopback(port);
  if (connect(s, (sockaddr*)&a, sizeof a) != 0) { close(s); return badSock; }
  noDelay(s);
  return Sock(s);
}

void closeSock(Sock s) { close(int(s)); }

long sendSome(Sock s, const char* p, size_t n) {
  ssize_t r = send(int(s), p, n, 0);
  if (r >= 0) return long(r);
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? -1 : -2;
}

long recvSome(Sock s, char* p, size_t n) {
  ssize_t r = recv(int(s), p, n, 0);
  if (r >= 0) return long(r);
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? -1 : -2;
}

void pollSocks(std::vector<PollItem>& items, int timeoutMs) {
  std::vector<pollfd> fds(items.size());
  for (size_t i = 0; i < items.size(); i++)
    fds[i] = {int(items[i].s), short(POLLIN | (items[i].wantWrite ? POLLOUT : 0)), 0};
  poll(fds.data(), nfds_t(fds.size()), timeoutMs);
  for (size_t i = 0; i < items.size(); i++) {
    items[i].readable = fds[i].revents & POLLIN;
    items[i].writable = fds[i].revents & POLLOUT;
    items[i].dead = fds[i].revents & (POLLERR | POLLHUP | POLLNVAL);
  }
}

int currentPid() { return int(getpid()); }

bool pidAlive(int pid) {
  if (pid <= 0) return false;
  return kill(pid_t(pid), 0) == 0 || errno == EPERM;
}

void randomBytes(void* p, size_t n) {
#ifdef __APPLE__
  arc4random_buf(p, n);
#else
  FILE* f = fopen("/dev/urandom", "rb");
  if (!f || fread(p, 1, n, f) != n) throw std::runtime_error("no random source");
  fclose(f);
#endif
}

uint64_t rssBytes() {
#ifdef __APPLE__
  mach_task_basic_info info;
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &count) == KERN_SUCCESS) return info.resident_size;
  return 0;
#else
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return uint64_t(u.ru_maxrss) * 1024;
#endif
}

bool writePrivateNoReplace(const fs::path& path, const std::string& data) {
  fs::path temp = path;
  temp += ".tmp" + std::to_string(getpid());
  int fd = open(temp.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
  if (fd < 0) throw std::runtime_error("can't write " + temp.string());
  size_t done = 0;
  while (done < data.size()) {
    ssize_t r = write(fd, data.data() + done, data.size() - done);
    if (r <= 0) { close(fd); unlink(temp.c_str()); throw std::runtime_error("can't write " + temp.string()); }
    done += size_t(r);
  }
  fsync(fd);
  close(fd);
  int r = link(temp.c_str(), path.c_str()); // link, unlike rename, fails if the target exists
  int e = errno;
  unlink(temp.c_str());
  if (r == 0) return true;
  if (e == EEXIST) return false;
  throw std::runtime_error("can't write " + path.string());
}

void makePrivateDir(const fs::path& path) { chmod(path.c_str(), 0700); }

FILE* openFile(const fs::path& path, const char* mode) { return fopen(path.c_str(), mode); }

void syncFile(FILE* f) {
  fflush(f);
  fsync(fileno(f));
}

void binaryStdout() {}

Mapping mapFile(const fs::path& path, size_t size) {
  int fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0 || ftruncate(fd, off_t(size)) != 0) throw std::runtime_error("can't map " + path.string());
  void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (p == MAP_FAILED) throw std::runtime_error("can't map " + path.string());
  Mapping m;
  m.data = p;
  m.size = size;
  return m;
}

void unmapFile(Mapping& m) {
  if (m.data) munmap(m.data, m.size);
  m = {};
}

static void (*stopFn)() = nullptr;
static void onSignal(int) { if (stopFn) stopFn(); }

void onStop(void (*fn)()) {
  stopFn = fn;
  struct sigaction sa{};
  sa.sa_handler = onSignal;
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
}

Proc spawn(const std::vector<std::string>& argv, const fs::path& stdoutFile) {
  std::vector<char*> args;
  for (auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  posix_spawn_file_actions_t acts;
  posix_spawn_file_actions_init(&acts);
  if (!stdoutFile.empty()) {
    posix_spawn_file_actions_addopen(&acts, 1, stdoutFile.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    posix_spawn_file_actions_addopen(&acts, 2, stdoutFile.c_str(), O_CREAT | O_WRONLY | O_APPEND, 0600);
  }
  pid_t pid = 0;
  int r = posix_spawn(&pid, args[0], &acts, nullptr, args.data(), environ);
  posix_spawn_file_actions_destroy(&acts);
  if (r != 0) throw std::runtime_error("can't start " + argv[0]);
  return {intptr_t(pid)};
}

bool waitProc(Proc& p, int timeoutMs, int& exitCode) {
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  for (;;) {
    int st = 0;
    pid_t r = waitpid(pid_t(p.handle), &st, WNOHANG);
    if (r == pid_t(p.handle)) {
      exitCode = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
      return true;
    }
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
}

void killProc(Proc& p) { kill(pid_t(p.handle), SIGKILL); }
} // namespace plat
