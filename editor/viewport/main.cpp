// Talks to the shell. Commands are flat JSON lines; assets come as files, so nothing large crosses the socket. [private]
#include "viewport.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using sock_t = SOCKET;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
#define CLOSESOCK close
#define INVALID_SOCKET (-1)
#endif

Shared g;
Options opt;
static sock_t cmdSock = INVALID_SOCKET, presentSock = INVALID_SOCKET;
static std::mutex sendLock;

double nowSeconds() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static sock_t dial(int port) {
  sock_t s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(s, (sockaddr*)&a, sizeof a) != 0) { CLOSESOCK(s); return INVALID_SOCKET; }
  int one = 1;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
  return s;
}

void sendEvent(const std::string& line) {
  std::lock_guard<std::mutex> l(sendLock);
  if (cmdSock == INVALID_SOCKET) return;
  std::string out = line + "\n";
  send(cmdSock, out.data(), (int)out.size(), 0);
}

void notifyPresent(int surface, uint64_t frame) {
  if (presentSock == INVALID_SOCKET) return;
  uint8_t msg[9];
  msg[0] = (uint8_t)surface;
  std::memcpy(msg + 1, &frame, 8);
  send(presentSock, (const char*)msg, 9, 0);
}

// Requests are flat JSON objects, so a key lookup is all the parsing this needs.
static bool field(const std::string& s, const char* key, std::string& out) {
  std::string k = std::string("\"") + key + "\"";
  size_t p = s.find(k);
  if (p == std::string::npos) return false;
  p = s.find(':', p + k.size());
  if (p == std::string::npos) return false;
  p++;
  while (p < s.size() && s[p] == ' ') p++;
  if (p < s.size() && s[p] == '"') {
    size_t e = s.find('"', p + 1);
    if (e == std::string::npos) return false;
    out = s.substr(p + 1, e - p - 1);
    return true;
  }
  size_t e = s.find_first_of(",}", p);
  out = s.substr(p, e == std::string::npos ? e : e - p);
  return true;
}
static void num(const std::string& s, const char* key, float& v) { std::string o; if (field(s, key, o)) v = (float)atof(o.c_str()); }

static std::string jsonText(const std::string& s) {
  std::string out = "\"";
  for (char c : s) { if (c == '"' || c == '\\') out += '\\'; out += c; }
  return out + "\"";
}

static std::string sceneJson() {
  std::string out = "{\"objects\":[";
  bool first = true;
  for (auto& o : g.placed) {
    char b[160];
    snprintf(b, sizeof b, "\"x\":%.4f,\"y\":%.4f,\"z\":%.4f,\"yaw\":%.4f,\"scale\":%.4f}", o.pos[0], o.pos[1], o.pos[2], o.yaw, o.scale);
    out += (first ? "{\"id\":" : ",{\"id\":") + jsonText(o.id) + ",\"key\":" + jsonText(o.key) + "," + b;
    first = false;
  }
  return out + "],\"overlay\":" + (g.overlay ? "true" : "false") + ",\"selected\":" + jsonText(g.selected) + ",\"selectedPart\":" + std::to_string(g.selectedPart) + ",\"held\":" + jsonText(g.held) + ",\"view\":" + jsonText(g.view) + ",\"light\":" + jsonText(g.light) + "}";
}

static std::string statsJson() {
  std::vector<float> ms = g.frameMs;
  std::sort(ms.begin(), ms.end());
  float p50 = ms.empty() ? 0 : ms[ms.size() / 2], p99 = ms.empty() ? 0 : ms[(size_t)(ms.size() * 0.99)];
  std::vector<float> work = g.workMs;
  std::sort(work.begin(), work.end());
  float w50 = work.empty() ? 0 : work[work.size() / 2], w99 = work.empty() ? 0 : work[(size_t)(work.size() * 0.99)];
  char b[260];
  snprintf(b, sizeof b, "{\"frame\":%llu,\"p50\":%.3f,\"p99\":%.3f,\"work50\":%.3f,\"work99\":%.3f,\"samples\":%zu,\"mode\":\"%s\",\"objects\":%zu,\"width\":%d,\"height\":%d}", (unsigned long long)g.frame.load(), p50, p99, w50, w99, ms.size(), opt.mode.c_str(), g.placed.size(), (int)g.size[0], (int)g.size[1]);
  return b;
}

static std::string handle(const std::string& line) {
  std::string cmd, rid = "0", tmp;
  field(line, "cmd", cmd);
  field(line, "rid", rid);
  std::string result = "true";
  if (cmd == "asset.load") { // outside the lock: this reads a file
    std::string file, error;
    field(line, "file", file);
    auto a = loadAsset(file, error);
    if (!a) return "{\"rid\":" + rid + ",\"error\":" + jsonText(error) + "}";
    std::lock_guard<std::mutex> l(g.lock);
    g.newAssets.push_back(a);
    return "{\"rid\":" + rid + ",\"result\":true}";
  }
  if (cmd == "asset.shape") { // a shape node meshed by keel_shapes, outside the lock too
    std::string error;
    auto a = shapeAsset(line, error);
    if (!a) return "{\"rid\":" + rid + ",\"error\":" + jsonText(error) + "}";
    std::lock_guard<std::mutex> l(g.lock);
    g.newAssets.push_back(a);
    return "{\"rid\":" + rid + ",\"result\":true}";
  }
  std::lock_guard<std::mutex> l(g.lock);
  if (cmd == "object.set") {
    std::string id;
    field(line, "id", id);
    Placed* o = nullptr;
    for (auto& e : g.placed) if (e.id == id) o = &e;
    if (!o) { g.placed.push_back({}); o = &g.placed.back(); o->id = id; }
    field(line, "key", o->key);
    field(line, "name", o->name);
    if (field(line, "x", tmp)) o->pos[0] = atof(tmp.c_str());
    if (field(line, "y", tmp)) o->pos[1] = atof(tmp.c_str());
    if (field(line, "z", tmp)) o->pos[2] = atof(tmp.c_str());
    if (field(line, "yaw", tmp)) o->yaw = atof(tmp.c_str());
    if (field(line, "scale", tmp)) o->scale = atof(tmp.c_str());
    g.placedStamp++;
  } else if (cmd == "object.clear") {
    g.placed.clear(); // the selection stays: the shell sends the scene again after every edit, and it's still picked
    g.placedStamp++;
  } else if (cmd == "object.select") {
    std::string id;
    field(line, "id", id);
    if (id != g.selected) g.selectedPart = -1; // the shell echoes a pick's own selection back: keep its part
    g.selected = id;
  } else if (cmd == "scene.get") {
    result = sceneJson();
  } else if (cmd == "stats.get") {
    result = statsJson();
  } else if (cmd == "overlay.set") {
    std::string on;
    field(line, "on", on);
    g.overlay = on == "true";
  } else if (cmd == "capture.frame") {
    field(line, "path", g.captureTo);
  } else if (cmd == "light.mode") {
    field(line, "mode", g.light);
  } else if (cmd == "view.mode") {
    field(line, "mode", g.view);
  } else if (cmd == "input.click") { // a test's click: the same as the native view's
    float x = 0.5f, y = 0.5f;
    num(line, "x", x); num(line, "y", y);
    g.inputs.push_back({1, x, y});
    g.inputs.push_back({3, x, y});
  } else if (cmd == "input.send") {
    Input in;
    float k = 0;
    num(line, "kind", k); num(line, "x", in.x); num(line, "y", in.y);
    in.kind = (int)k;
    g.inputs.push_back(in);
  } else if (cmd == "handle.at") { // where a handle's tip is, for tests
    float a = 0;
    num(line, "axis", a);
    int i = std::clamp((int)a, 0, 2);
    char b[120];
    snprintf(b, sizeof b, "{\"x\":%.5f,\"y\":%.5f,\"mid\":[%.5f,%.5f]}", g.handles[i][0], g.handles[i][1], g.handleMid[0], g.handleMid[1]);
    result = b;
  } else if (cmd == "pick") { // answered by the frame loop
    PickAsk p;
    p.rid = rid;
    num(line, "x", p.x); num(line, "y", p.y);
    g.picks.push_back(p);
    return "";
  } else if (cmd == "floor.at") { // where a drag from a panel lands, answered by the frame loop
    PickAsk p;
    p.rid = rid;
    num(line, "x", p.x); num(line, "y", p.y);
    g.floors.push_back(p);
    return "";
  } else if (cmd == "view.rect") {
    float scale = 1, r[4] = {0, 0, 0, 0};
    num(line, "scale", scale);
    num(line, "x", r[0]); num(line, "y", r[1]); num(line, "w", r[2]); num(line, "h", r[3]);
    for (int i = 0; i < 4; i++) g.rect[i] = r[i] * scale;
    g.rectStamp++;
    if (r[2] >= 16 && r[3] >= 16) { g.size = {r[2] * scale, r[3] * scale}; g.sizeStamp++; }
  } else if (cmd == "view.parent") {
    std::string hwnd;
    field(line, "hwnd", hwnd);
    g.newParent = strtoull(hwnd.c_str(), nullptr, 0);
  } else {
    return "{\"rid\":" + rid + ",\"error\":\"unknown command " + cmd + "\"}";
  }
  return "{\"rid\":" + rid + ",\"result\":" + result + "}";
}

static void commandLoop() {
  std::string buf;
  char chunk[4096];
  while (!g.stop) {
    int n = (int)recv(cmdSock, chunk, sizeof chunk, 0);
    if (n <= 0) break;
    buf.append(chunk, n);
    size_t p;
    while ((p = buf.find('\n')) != std::string::npos) {
      std::string line = buf.substr(0, p);
      buf.erase(0, p + 1);
      if (line.empty()) continue;
      std::string reply = handle(line);
      if (!reply.empty()) sendEvent(reply);
    }
  }
  // The shell went away: nothing here is worth keeping.
  std::exit(0);
}

// The shell's native view sends 12 bytes an input, so a click skips the panels' JS.
static void inputLoop() {
  uint8_t m[12];
  for (;;) {
    size_t got = 0;
    while (got < 12) { int n = (int)recv(presentSock, (char*)m + got, (int)(12 - got), 0); if (n <= 0) return; got += n; }
    Input in;
    in.kind = m[0];
    std::memcpy(&in.x, m + 4, 4);
    std::memcpy(&in.y, m + 8, 4);
    std::lock_guard<std::mutex> l(g.lock);
    g.inputs.push_back(in);
  }
}

// PNG with stored deflate blocks: big files, no dependency, and an agent can open them.
static uint32_t crc(const uint8_t* d, size_t n, uint32_t c = 0xffffffffu) {
  for (size_t i = 0; i < n; i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1))); }
  return c;
}
static void chunk(std::ofstream& f, const char* type, const std::vector<uint8_t>& data) {
  uint8_t len[4] = {(uint8_t)(data.size() >> 24), (uint8_t)(data.size() >> 16), (uint8_t)(data.size() >> 8), (uint8_t)data.size()};
  f.write((char*)len, 4); f.write(type, 4);
  if (!data.empty()) f.write((const char*)data.data(), data.size());
  uint32_t c = crc((const uint8_t*)type, 4);
  c = ~crc(data.data(), data.size(), c);
  uint8_t cb[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
  f.write((char*)cb, 4);
}
void writePng(const std::string& path, const uint8_t* rgba, int w, int h) {
  std::vector<uint8_t> raw; raw.reserve((size_t)(w * 3 + 1) * h);
  for (int y = 0; y < h; y++) {
    raw.push_back(0);
    const uint8_t* p = rgba + (size_t)y * w * 4;
    for (int x = 0; x < w; x++, p += 4) { raw.push_back(p[0]); raw.push_back(p[1]); raw.push_back(p[2]); }
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
  for (size_t p = 0; p < raw.size();) {
    size_t n = std::min<size_t>(65535, raw.size() - p);
    z.push_back(p + n == raw.size());
    z.push_back(n & 255); z.push_back(n >> 8); z.push_back(~n & 255); z.push_back((~n >> 8) & 255);
    z.insert(z.end(), raw.begin() + p, raw.begin() + p + n);
    p += n;
  }
  uint32_t ad = (b << 16) | a;
  for (int s = 24; s >= 0; s -= 8) z.push_back((ad >> s) & 255);
  std::ofstream f(path, std::ios::binary);
  const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  f.write((const char*)sig, 8);
  std::vector<uint8_t> hdr = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 2, 0, 0, 0};
  chunk(f, "IHDR", hdr); chunk(f, "IDAT", z); chunk(f, "IEND", {});
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--port") opt.port = atoi(next().c_str());
    else if (a == "--size") { std::string s = next(); opt.width = atoi(s.c_str()); opt.height = atoi(s.c_str() + s.find('x') + 1); }
    else if (a == "--mode") opt.mode = next();
    else if (a == "--shm") opt.shm = next();
    else if (a == "--parent") opt.parent = (uintptr_t)strtoull(next().c_str(), nullptr, 0);
    else if (a == "--cursor") opt.cursor = next();
  }
  g.size = {(float)opt.width, (float)opt.height};
#ifdef _WIN32
  WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  cmdSock = dial(opt.port);
  if (cmdSock == INVALID_SOCKET) { fprintf(stderr, "viewport: no shell on port %d\n", opt.port); return 2; }
  if (opt.mode == "surface") {
    presentSock = dial(opt.port + 1);
    if (presentSock != INVALID_SOCKET) std::thread(inputLoop).detach();
  }
  std::thread(commandLoop).detach();
  return runRender();
}
