// Windows side of platform.hpp. [private]
// core.json gets a protected DACL with one entry, full control for the current user's SID, so it doesn't inherit
// from the folder. Administrators and SYSTEM can still take ownership; Windows has no way to stop that.
#include "platform.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <fcntl.h>
#include <io.h>
#include <psapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <stdexcept>

namespace plat {
const Sock badSock = Sock(INVALID_SOCKET);

static std::wstring wide(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

static std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

fs::path fromUtf8(const std::string& s) { return fs::path(wide(s)); }
std::string toUtf8(const fs::path& p) { return narrow(p.wstring()); }

std::vector<std::string> utf8Args(int, char**) {
  int n = 0;
  wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
  std::vector<std::string> out;
  for (int i = 0; i < n; i++) out.push_back(narrow(w[i]));
  LocalFree(w);
  return out;
}

void netInit() {
  WSADATA d;
  WSAStartup(MAKEWORD(2, 2), &d);
}

static void noDelay(SOCKET s) {
  BOOL one = TRUE;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
}

void setNonblock(Sock s) {
  u_long on = 1;
  ioctlsocket(SOCKET(s), FIONBIO, &on);
}

static sockaddr_in loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(u_short(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

Sock listenLoopback(int& port) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == INVALID_SOCKET) throw std::runtime_error("socket failed");
  BOOL excl = TRUE;
  setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
  sockaddr_in a = loopback(0);
  int len = sizeof a;
  if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, 64) != 0 || getsockname(s, (sockaddr*)&a, &len) != 0) {
    closesocket(s);
    throw std::runtime_error("can't listen on 127.0.0.1");
  }
  port = ntohs(a.sin_port);
  setNonblock(Sock(s));
  return Sock(s);
}

Sock acceptClient(Sock l) {
  SOCKET s = accept(SOCKET(l), nullptr, nullptr);
  if (s == INVALID_SOCKET) return badSock;
  setNonblock(Sock(s));
  noDelay(s);
  return Sock(s);
}

Sock dialLoopback(int port) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == INVALID_SOCKET) return badSock;
  sockaddr_in a = loopback(port);
  if (connect(s, (sockaddr*)&a, sizeof a) != 0) { closesocket(s); return badSock; }
  noDelay(s);
  return Sock(s);
}

void closeSock(Sock s) { closesocket(SOCKET(s)); }

static long ioError() { return WSAGetLastError() == WSAEWOULDBLOCK ? -1 : -2; }

long sendSome(Sock s, const char* p, size_t n) {
  int r = send(SOCKET(s), p, int(n > 1 << 30 ? 1 << 30 : n), 0);
  return r == SOCKET_ERROR ? ioError() : long(r);
}

long recvSome(Sock s, char* p, size_t n) {
  int r = recv(SOCKET(s), p, int(n > 1 << 30 ? 1 << 30 : n), 0);
  return r == SOCKET_ERROR ? ioError() : long(r);
}

void pollSocks(std::vector<PollItem>& items, int timeoutMs) {
  std::vector<WSAPOLLFD> fds(items.size());
  for (size_t i = 0; i < items.size(); i++) {
    fds[i].fd = SOCKET(items[i].s);
    fds[i].events = short(POLLRDNORM | (items[i].wantWrite ? POLLWRNORM : 0));
    fds[i].revents = 0;
  }
  WSAPoll(fds.data(), ULONG(fds.size()), timeoutMs);
  for (size_t i = 0; i < items.size(); i++) {
    items[i].readable = fds[i].revents & POLLRDNORM;
    items[i].writable = fds[i].revents & POLLWRNORM;
    items[i].dead = fds[i].revents & (POLLERR | POLLHUP | POLLNVAL);
  }
}

int currentPid() { return int(GetCurrentProcessId()); }

bool pidAlive(int pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
  if (!h) return GetLastError() == ERROR_ACCESS_DENIED;
  DWORD code = 0;
  BOOL ok = GetExitCodeProcess(h, &code);
  CloseHandle(h);
  return ok && code == STILL_ACTIVE;
}

void randomBytes(void* p, size_t n) {
  if (BCryptGenRandom(nullptr, (PUCHAR)p, ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
    throw std::runtime_error("no random source");
}

uint64_t rssBytes() {
  PROCESS_MEMORY_COUNTERS c{};
  GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c);
  return c.WorkingSetSize;
}

// "D:P(A;;FA;;;<sid>)": protected DACL, one allow entry, full access for this user.
static std::wstring userOnlySddl() {
  HANDLE tok;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) throw std::runtime_error("can't read process token");
  DWORD n = 0;
  GetTokenInformation(tok, TokenUser, nullptr, 0, &n);
  std::vector<char> buf(n);
  BOOL ok = GetTokenInformation(tok, TokenUser, buf.data(), n, &n);
  CloseHandle(tok);
  LPWSTR sid = nullptr;
  if (!ok || !ConvertSidToStringSidW(((TOKEN_USER*)buf.data())->User.Sid, &sid)) throw std::runtime_error("can't read user SID");
  std::wstring s = L"D:P(A;;FA;;;" + std::wstring(sid) + L")";
  LocalFree(sid);
  return s;
}

bool writePrivateNoReplace(const fs::path& path, const std::string& data) {
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(userOnlySddl().c_str(), SDDL_REVISION_1, &sd, nullptr))
    throw std::runtime_error("can't build file permissions");
  SECURITY_ATTRIBUTES sa{sizeof sa, sd, FALSE};
  fs::path temp = path;
  temp += L".tmp" + std::to_wstring(GetCurrentProcessId());
  HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  LocalFree(sd);
  if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("can't write " + toUtf8(temp));
  DWORD done = 0;
  BOOL ok = WriteFile(h, data.data(), DWORD(data.size()), &done, nullptr) && done == data.size() && FlushFileBuffers(h);
  CloseHandle(h);
  if (!ok) { DeleteFileW(temp.c_str()); throw std::runtime_error("can't write " + toUtf8(temp)); }
  if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) return true; // no REPLACE flag: fails if present
  DWORD e = GetLastError();
  DeleteFileW(temp.c_str());
  if (e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS) return false;
  throw std::runtime_error("can't write " + toUtf8(path));
}

void makePrivateDir(const fs::path&) {} // Windows has no folder mode; core.json carries its own DACL

FILE* openFile(const fs::path& path, const char* mode) {
  return _wfopen(path.c_str(), wide(mode).c_str());
}

void syncFile(FILE* f) {
  fflush(f);
  _commit(_fileno(f));
}

void binaryStdout() { _setmode(_fileno(stdout), _O_BINARY); }

Mapping mapFile(const fs::path& path, size_t size) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) throw std::runtime_error("can't map " + toUtf8(path));
  HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READWRITE, DWORD(uint64_t(size) >> 32), DWORD(size), nullptr);
  void* p = m ? MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, size) : nullptr;
  if (!p) {
    if (m) CloseHandle(m);
    CloseHandle(f);
    throw std::runtime_error("can't map " + toUtf8(path));
  }
  Mapping out;
  out.data = p;
  out.size = size;
  out.file = uintptr_t(f);
  out.map = uintptr_t(m);
  return out;
}

void unmapFile(Mapping& m) {
  if (m.data) {
    UnmapViewOfFile(m.data);
    CloseHandle(HANDLE(m.map));
    CloseHandle(HANDLE(m.file));
  }
  m = {};
}

static void (*stopFn)() = nullptr;
static BOOL WINAPI onCtrl(DWORD) {
  if (stopFn) stopFn();
  return TRUE;
}

void onStop(void (*fn)()) {
  stopFn = fn;
  SetConsoleCtrlHandler(onCtrl, TRUE);
}

Proc spawn(const std::vector<std::string>& argv, const fs::path& stdoutFile) {
  std::wstring cmd;
  for (auto& a : argv) {
    if (!cmd.empty()) cmd += L' ';
    // CommandLineToArgvW's rules: backslashes double only ahead of a quote.
    cmd += L'"';
    size_t slashes = 0;
    for (wchar_t c : wide(a)) {
      if (c == L'\\') { slashes++; cmd += c; continue; }
      if (c == L'"') { cmd.append(slashes + 1, L'\\'); }
      slashes = 0;
      cmd += c;
    }
    cmd.append(slashes, L'\\');
    cmd += L'"';
  }
  STARTUPINFOW si{};
  si.cb = sizeof si;
  HANDLE out = INVALID_HANDLE_VALUE;
  if (!stdoutFile.empty()) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    out = CreateFileW(stdoutFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                      FILE_ATTRIBUTE_NORMAL, nullptr);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out;
    si.hStdError = out;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  }
  PROCESS_INFORMATION pi{};
  BOOL ok = CreateProcessW(wide(argv[0]).c_str(), cmd.data(), nullptr, nullptr, !stdoutFile.empty(), 0, nullptr, nullptr, &si, &pi);
  if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
  if (!ok) throw std::runtime_error("can't start " + argv[0]);
  CloseHandle(pi.hThread);
  return {intptr_t(pi.hProcess)};
}

bool waitProc(Proc& p, int timeoutMs, int& exitCode) {
  if (WaitForSingleObject(HANDLE(p.handle), DWORD(timeoutMs)) != WAIT_OBJECT_0) return false;
  DWORD code = 0;
  GetExitCodeProcess(HANDLE(p.handle), &code);
  exitCode = int(code);
  CloseHandle(HANDLE(p.handle));
  p.handle = 0;
  return true;
}

void killProc(Proc& p) { TerminateProcess(HANDLE(p.handle), 9); }
} // namespace plat
