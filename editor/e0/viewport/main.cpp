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

static void parseColor(const std::string& hex, Obj& o) {
  if (hex.size() != 7 || hex[0] != '#') return;
  long c = strtol(hex.c_str() + 1, nullptr, 16);
  o.r = ((c >> 16) & 255) / 255.f; o.g = ((c >> 8) & 255) / 255.f; o.b = (c & 255) / 255.f;
}
static std::string hexColor(const Obj& o) {
  char b[16];
  snprintf(b, sizeof b, "#%02x%02x%02x", (int)std::lround(o.r * 255), (int)std::lround(o.g * 255), (int)std::lround(o.b * 255));
  return b;
}

static std::string sceneJson() {
  std::string out = "{\"objects\":[";
  bool first = true;
  for (auto& o : g.objs) {
    char b[256];
    snprintf(b, sizeof b, "{\"id\":\"%s\",\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"rot\":%.2f,\"color\":\"%s\",\"visible\":%s}", o.id.c_str(), o.x, o.y, o.w, o.h, o.rot, hexColor(o).c_str(), o.visible ? "true" : "false");
    out += (first ? "" : ",") + std::string(b);
    first = false;
  }
  return out + "],\"overlay\":" + (g.overlay ? "true" : "false") + "}";
}

static std::string statsJson() {
  std::vector<float> ms = g.frameMs;
  std::sort(ms.begin(), ms.end());
  float p50 = ms.empty() ? 0 : ms[ms.size() / 2], p99 = ms.empty() ? 0 : ms[(size_t)(ms.size() * 0.99)];
  char b[160];
  snprintf(b, sizeof b, "{\"flash\":%u,\"frame\":%llu,\"p50\":%.3f,\"p99\":%.3f,\"samples\":%zu,\"mode\":\"%s\"}", g.flash.load(), (unsigned long long)g.frame.load(), p50, p99, ms.size(), opt.mode.c_str());
  return b;
}

static std::string handle(const std::string& line) {
  std::string cmd, rid = "0";
  field(line, "cmd", cmd);
  field(line, "rid", rid);
  std::string result = "true";
  std::lock_guard<std::mutex> l(g.lock);
  if (cmd == "scene.set") {
    std::string id, tmp;
    field(line, "id", id);
    Obj* o = nullptr;
    for (auto& e : g.objs) if (e.id == id) o = &e;
    if (!o && (int)g.objs.size() < kMaxObjs) { g.objs.push_back({}); o = &g.objs.back(); o->id = id; }
    if (o) {
      num(line, "x", o->x); num(line, "y", o->y); num(line, "w", o->w); num(line, "h", o->h); num(line, "rot", o->rot);
      if (field(line, "color", tmp)) parseColor(tmp, *o);
      if (field(line, "visible", tmp)) o->visible = tmp == "true";
    }
  } else if (cmd == "scene.get") {
    result = sceneJson();
  } else if (cmd == "stats.get") {
    result = statsJson();
  } else if (cmd == "overlay.set") {
    std::string on;
    field(line, "on", on);
    g.overlay = on == "true";
  } else if (cmd == "capture.frame") {
    std::string path;
    field(line, "path", path);
    g.captureTo = path;
  } else if (cmd == "input.click") {
    g.flash++;
  } else if (cmd == "view.rect") {
    float scale = 1;
    num(line, "scale", scale);
    num(line, "x", g.rect[0]); num(line, "y", g.rect[1]); num(line, "w", g.rect[2]); num(line, "h", g.rect[3]);
    for (float& v : g.rect) v *= scale;
    g.rectStamp++;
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
      if (!line.empty()) sendEvent(handle(line));
    }
  }
  // The shell went away: nothing here is worth keeping.
  std::exit(0);
}

void fillUniforms(Uniforms& u, float time) {
  std::lock_guard<std::mutex> l(g.lock);
  u.res[0] = (float)g.width; u.res[1] = (float)g.height; u.time = time;
  int n = 0;
  for (auto& o : g.objs) {
    if (!o.visible || n >= kMaxObjs) continue;
    bool wrong = opt.plantBug && o.id == "wing_r"; // gate 12: the picture disagrees with scene.get
    float a = o.rot * 3.14159265f / 180.f;
    auto& d = u.o[n++];
    d.xywh[0] = o.x; d.xywh[1] = wrong ? o.y + 0.22f : o.y; d.xywh[2] = o.w; d.xywh[3] = o.h;
    d.cs[0] = std::cos(a); d.cs[1] = std::sin(a); d.cs[2] = d.cs[3] = 0;
    d.rgba[0] = wrong ? 1.f : o.r; d.rgba[1] = wrong ? 0.f : o.g; d.rgba[2] = wrong ? 0.8f : o.b; d.rgba[3] = 1;
  }
  u.count = (float)n;
  u.flash = (float)(g.flash.load() & 1);
  u.overlay = g.overlay ? 1.f : 0.f;
  u.stamp = (float)(g.frame.load() & 0xffff);
  u.pad = 0;
}

// Same picture as the shaders, smaller, for the readback path.
void renderCpu(uint8_t* bgra, int w, int h, const Uniforms& u) {
  float aspect = (float)w / (float)h;
  for (int y = 0; y < h; y++) {
    uint8_t* p = bgra + (size_t)y * w * 4;
    float v = (float)y / h;
    for (int x = 0; x < w; x++, p += 4) {
      float fx = (float)x / w;
      bool grid = (x % 48 == 0) || (y % 48 == 0);
      float r = 0.02f + v * 0.04f, gn = 0.03f + v * 0.05f, b = 0.05f + v * 0.09f;
      if (grid) { r += 0.05f; gn += 0.06f; b += 0.08f; }
      float sw = u.time * 0.2f; sw -= std::floor(sw);
      if (std::fabs(fx - sw) < 0.002f) { r = 0.55f; gn = 0.6f; b = 1; }
      for (int i = 0; i < (int)u.count; i++) {
        auto& o = u.o[i];
        float dx = (fx - o.xywh[0]) * aspect, dy = v - o.xywh[1];
        float lx = (dx * o.cs[0] + dy * o.cs[1]) / aspect, ly = -dx * o.cs[1] + dy * o.cs[0];
        if (std::fabs(lx) < o.xywh[2] * 0.5f && std::fabs(ly) < o.xywh[3] * 0.5f) { r = o.rgba[0]; gn = o.rgba[1]; b = o.rgba[2]; }
      }
      if (std::fabs(fx - 0.5f) < 0.03f && v < 0.04f) { float f = u.flash; r = f; gn = f; b = f; }
      if (u.overlay > 0.5f && (x == w / 2 || y == h / 2)) { r = 1; gn = 0.83f; b = 0.47f; }
      p[0] = (uint8_t)(b * 255); p[1] = (uint8_t)(gn * 255); p[2] = (uint8_t)(r * 255); p[3] = 255;
    }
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
void writePng(const std::string& path, const uint8_t* bgra, int w, int h, int stride) {
  std::vector<uint8_t> raw; raw.reserve((size_t)(w * 3 + 1) * h);
  for (int y = 0; y < h; y++) {
    raw.push_back(0);
    const uint8_t* p = bgra + (size_t)y * stride;
    for (int x = 0; x < w; x++, p += 4) { raw.push_back(p[2]); raw.push_back(p[1]); raw.push_back(p[0]); }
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
    else if (a == "--plant-bug") opt.plantBug = true;
  }
  g.width = opt.width; g.height = opt.height;
#ifdef _WIN32
  WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  if (opt.mode != "bare" || opt.port) {
    cmdSock = dial(opt.port);
    if (cmdSock == INVALID_SOCKET && opt.mode != "bare") { fprintf(stderr, "viewport: no shell on port %d\n", opt.port); return 2; }
    if (opt.mode == "surface") {
      presentSock = dial(opt.port + 1);
      // The shell's native view writes one byte per click here, so input skips the panels' JS.
      if (presentSock != INVALID_SOCKET) std::thread([] {
        char c;
        while (recv(presentSock, &c, 1, 0) == 1) g.flash++;
      }).detach();
    }
    if (cmdSock != INVALID_SOCKET) std::thread(commandLoop).detach();
  }
  return runGpu();
}
