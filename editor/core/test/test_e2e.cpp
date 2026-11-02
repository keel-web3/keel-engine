// Runs the real keel-core and keel binaries against a copy of the orbit-run fixture. [private]
#include "check.hpp"
#include "client.hpp"
#include "engine.hpp"
#include "platform.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

namespace fs = std::filesystem;

static std::string coreBin, cliBin;
static fs::path fixture;

static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Rig : TempDir {
  plat::Proc core;
  bool running = false;
  explicit Rig(const std::string& n) : TempDir(n) { fs::copy(fixture, path, fs::copy_options::recursive); }
  ~Rig() { stop(); }

  void start() {
    fs::path log = path.parent_path() / (path.filename().string() + ".log");
    core = plat::spawn({coreBin, "--project", path.string()}, log);
    running = true;
    for (int i = 0; i < 1000 && !fs::exists(path / ".keel" / "local" / "core.json"); i++) sleepMs(5);
    CHECK(fs::exists(path / ".keel" / "local" / "core.json"));
  }
  void stop() {
    if (!running) return;
    plat::killProc(core);
    int code;
    plat::waitProc(core, 5000, code);
    running = false;
  }
  void connect(Client& c, const std::string& actor) {
    CoreInfo i = readCoreInfo(path);
    c.connect(i.port, i.token, actor, "test");
  }
  /** Runs the CLI and returns its output; exit code goes in `code`. */
  std::string cli(std::vector<std::string> args, int& code) {
    fs::path out = path.parent_path() / (path.filename().string() + ".out");
    args.insert(args.begin(), {cliBin, "--project", path.string()});
    plat::Proc p = plat::spawn(args, out);
    CHECK(plat::waitProc(p, 20000, code));
    std::string text;
    readFile(out, text);
    return text;
  }
  std::string ok(std::vector<std::string> args) {
    int code = -1;
    std::string out = cli(std::move(args), code);
    if (code != 0) throw std::runtime_error("cli failed: " + out);
    return out;
  }
};

static Json params(const char* text) { Json j; CHECK(Json::parse(text, j)); return j; }

static Json setParams(const std::string& path, Json value) {
  Json p;
  p["path"] = path;
  p["value"] = std::move(value);
  return p;
}

static void digest_two_clients() {
  Rig r("digest");
  r.start();
  Client a, b;
  r.connect(a, "you");
  r.connect(b, "agent:art");
  a.call("op.set", setParams("objects/ship/engine_heat", 0.75));
  b.call("op.set", setParams("objects/ship/speed_cap", 650));
  Json da = a.call("state.digest"), db = b.call("state.digest");
  CHECK_EQ(da, db);
  CHECK_EQ(da.find("digest")->asString().size(), size_t(64));
  CHECK_EQ(da.find("head")->asInt(), int64_t(2));
  CHECK_EQ(a.call("state.get"), b.call("state.get"));
  // A client that arrives later agrees too.
  Client c;
  r.connect(c, "cli");
  CHECK_EQ(c.call("state.digest"), da);
}

static void broadcast() {
  Rig r("broadcast");
  r.start();
  Client a, b;
  r.connect(a, "you");
  r.connect(b, "agent:art");
  a.call("op.set", setParams("objects/ship/engine_heat", 0.75));
  Json ev;
  CHECK(b.nextEvent(ev, 2000));
  CHECK_EQ(ev.find("method")->asString(), std::string("op.applied"));
  CHECK_EQ(ev.find("params")->find("by")->asString(), std::string("you"));
  CHECK_EQ(*ev.find("params")->find("op")->find("after"), Json(0.75));
  CHECK(!ev.find("id"));
  CHECK(a.nextEvent(ev, 2000)); // the caller hears it as well
  CHECK_EQ(ev.find("method")->asString(), std::string("op.applied"));

  a.call("history.undo");
  CHECK(b.nextEvent(ev, 2000));
  CHECK(ev.find("params")->find("op")->find("undoes"));
  CHECK(b.nextEvent(ev, 2000));
  CHECK_EQ(ev.find("method")->asString(), std::string("history.moved"));
  CHECK_EQ(ev.find("params")->find("head")->asInt(), int64_t(0));

  a.call("layout.save", params(R"({"name":"Compact","layout":{"a":1}})"));
  CHECK(b.nextEvent(ev, 2000));
  CHECK_EQ(ev.find("method")->asString(), std::string("layout.changed"));
  a.call("labels.set", params(R"({"key":"panel.hud","text":"Dash"})"));
  CHECK(b.nextEvent(ev, 2000));
  CHECK_EQ(ev.find("method")->asString(), std::string("labels.changed"));

  // Errors carry a stable code.
  CHECK_CODE(a.call("state.get", params(R"({"path":"objects/none"})")), RpcError, "no_path");
  CHECK_CODE(a.call("nope"), RpcError, "no_method");
  CHECK_CODE(a.call("op.set", params(R"({"path":"a"})")), RpcError, "bad_params");
  Client c;
  r.connect(c, "me");
  CHECK_CODE(c.call("history.undo"), RpcError, "nothing_to_undo");

  // Bad bytes don't kill a session or Core.
  Json reply;
  CHECK(c.raw("{oops\n", reply));
  CHECK_EQ(reply.find("error")->find("data")->find("code")->asString(), std::string("bad_json"));
  CHECK(c.call("core.stats").find("uptime"));
}

static void bad_token() {
  Rig r("token");
  r.start();
  CoreInfo i = readCoreInfo(r.path);
  Client c;
  CHECK_CODE(c.connect(i.port, "wrong", "you", "test"), RpcError, "bad_token");
  Json reply;
  CHECK(!c.raw("{}\n", reply)); // and Core closed it
  Client d;
  CHECK_CODE(d.connect(i.port, i.token.substr(0, i.token.size() - 1) + (i.token.back() == '0' ? "1" : "0"), "you", "test"), RpcError, "bad_token");
  Client e;
  r.connect(e, "you"); // the right one still works
  CHECK_EQ(e.call("history.heads").find("head")->asInt(), int64_t(0));
}

static void hello_required() {
  Rig r("hello");
  r.start();
  CoreInfo i = readCoreInfo(r.path);
  Client c;
  CHECK(c.dial(i.port));
  Json reply;
  CHECK(c.raw(R"({"jsonrpc":"2.0","id":1,"method":"state.get"})" "\n", reply));
  CHECK_EQ(reply.find("error")->find("data")->find("code")->asString(), std::string("hello_required"));
  CHECK(!c.raw(R"({"jsonrpc":"2.0","id":2,"method":"state.get"})" "\n", reply));
  Client d;
  CHECK(d.dial(i.port));
  CHECK(d.raw("not json\n", reply));
  CHECK(!d.raw("{}\n", reply));
}

static void second_core_refused() {
  Rig r("second");
  r.start();
  std::string before;
  CHECK(readFile(r.path / ".keel" / "local" / "core.json", before));
  fs::path out = r.path.parent_path() / (r.path.filename().string() + ".second");
  plat::Proc p = plat::spawn({coreBin, "--project", r.path.string()}, out);
  int code = -1;
  CHECK(plat::waitProc(p, 5000, code));
  CHECK_EQ(code, 3);
  std::string after;
  CHECK(readFile(r.path / ".keel" / "local" / "core.json", after));
  CHECK_EQ(after, before); // the running Core keeps its claim
  Client c;
  r.connect(c, "you");
  c.call("core.stats");
}

static void stale_takeover() {
  Rig r("stale");
  r.start();
  r.stop(); // killed, so core.json still names a dead pid
  CHECK(fs::exists(r.path / ".keel" / "local" / "core.json"));
  CoreInfo old = readCoreInfo(r.path);
  r.start();
  sleepMs(50);
  CoreInfo now = readCoreInfo(r.path);
  for (int i = 0; i < 200 && now.pid == old.pid; i++) { sleepMs(5); now = readCoreInfo(r.path); }
  CHECK(now.pid != old.pid);
  CHECK(now.token != old.token);
  Client c;
  r.connect(c, "you");
  c.call("core.stats");
}

static void crash_recovery() {
  Rig r("crash");
  r.start();
  std::string want;
  {
    Client a;
    r.connect(a, "you");
    for (int i = 0; i < 20; i++) a.call("op.set", setParams("objects/ship/speed_cap", 600 + i));
    want = a.call("state.digest").find("digest")->asString(); // announced, so it must survive
  }
  r.stop();
  r.start();
  sleepMs(50);
  for (int i = 0; i < 200; i++) {
    CoreInfo c = readCoreInfo(r.path);
    if (plat::pidAlive(c.pid) && c.pid != 0) break;
    sleepMs(5);
  }
  Client b;
  for (int i = 0; ; i++) {
    try { r.connect(b, "you"); break; }
    catch (const RpcError&) { CHECK(i < 200); b.close(); sleepMs(5); }
  }
  Json d = b.call("state.digest");
  CHECK_EQ(d.find("digest")->asString(), want);
  CHECK_EQ(d.find("head")->asInt(), int64_t(20));
  b.call("history.undo");
  Json p;
  p["path"] = "objects/ship/speed_cap";
  CHECK_EQ(b.call("state.get", p), Json(618));
}

static void core_json_private() {
  Rig r("private");
  r.start();
  fs::path f = r.path / ".keel" / "local" / "core.json";
  std::string text;
  CHECK(readFile(f, text));
  Json j;
  CHECK(Json::parse(text, j));
  CHECK_EQ(j.find("protocol")->asString(), std::string("keel-editor@1"));
  CHECK(j.find("port")->isInt());
  CHECK(j.find("pid")->isInt());
  CHECK(j.find("token")->asString().size() >= 32);
#ifndef _WIN32
  auto perms = fs::status(f).permissions();
  using P = fs::perms;
  CHECK((perms & (P::group_all | P::others_all)) == P::none);
  CHECK((fs::status(f.parent_path()).permissions() & (P::group_all | P::others_all)) == P::none);
#endif
}

static void rpc_1000() {
  Rig r("rpc");
  r.start();
  Client a;
  r.connect(a, "you");
  Json first = a.call("state.digest");
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; i++) a.call("op.set", setParams("objects/ship/k" + std::to_string(i % 16), i));
  auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; i++) a.call("history.undo");
  auto t2 = std::chrono::steady_clock::now();
  Json last = a.call("state.digest");
  CHECK_EQ(*last.find("digest"), *first.find("digest"));
  CHECK_EQ(last.find("head")->asInt(), int64_t(0));
  auto ms = [](auto x, auto y) { return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(y - x).count(); };
  printf("over TCP: 1000 ops %lld ms, 1000 undos %lld ms\n", ms(t0, t1), ms(t1, t2));
  CHECK(ms(t0, t2) < 30000);
}

static void cli_end_to_end() {
  Rig r("cli");
  r.start();
  int code = -1;
  CHECK_EQ(r.ok({"--json", "state", "get", "objects/ship/engine_heat"}), std::string("0.6\n"));
  CHECK(r.ok({"state", "get", "objects/ship"}).find("\"speed_cap\": 600") != std::string::npos);
  std::string d0 = r.ok({"state", "digest"});
  CHECK(d0.find("head 0") != std::string::npos);
  CHECK_EQ(r.ok({"set", "objects/ship/engine_heat", "0.75"}), std::string("op 1\n"));
  r.ok({"--actor", "agent:art", "set", "objects/ship/speed_cap", "650"});
  CHECK(r.ok({"history", "--limit", "1"}).find("agent:art") != std::string::npos);
  std::string h = r.ok({"history", "--json"});
  Json j;
  CHECK(Json::parse(h, j));
  CHECK_EQ(j.find("ops")->asArray().size(), size_t(2));
  CHECK_EQ(j.find("ops")->asArray()[0].find("id")->asInt(), int64_t(2)); // newest first

  CHECK(r.ok({"undo"}).find("undone: 1") != std::string::npos); // cli's op, not the agent's
  CHECK(r.ok({"state", "get", "objects/ship/speed_cap"}).find("650") != std::string::npos);
  CHECK(r.ok({"state", "get", "objects/ship/engine_heat"}).find("0.6") != std::string::npos);
  r.ok({"redo"});
  CHECK(r.ok({"state", "get", "objects/ship/engine_heat"}).find("0.75") != std::string::npos);
  r.ok({"undo", "--actor", "agent:art"});
  CHECK(r.ok({"state", "get", "objects/ship/speed_cap"}).find("600") != std::string::npos);

  r.ok({"layout", "save", "Wide", R"({"docks":[1,2]})"});
  CHECK_EQ(r.ok({"layout", "list"}), std::string("Wide\n"));
  CHECK(r.ok({"layout", "get", "Wide"}).find("docks") != std::string::npos);
  CHECK(fs::exists(r.path / ".keel" / "layouts" / "Wide.json"));
  r.ok({"layout", "delete", "Wide"});
  CHECK_EQ(r.ok({"layout", "list"}), std::string(""));
  r.cli({"layout", "get", "Wide"}, code);
  CHECK_EQ(code, 1);
  r.cli({"layout", "save", "../evil", "{}"}, code);
  CHECK_EQ(code, 1);

  std::string page = r.ok({"table", "page", "test", "998", "5"});
  CHECK(page.find("\"id\":999") != std::string::npos);
  CHECK(page.find("pirate-998") != std::string::npos);
  CHECK_EQ(std::count(page.begin(), page.end(), '\n'), 2);
  Client c;
  r.connect(c, "t");
  Json t = c.call("table.open", params(R"({"name":"test"})"));
  CHECK_EQ(t.find("rows")->asInt(), int64_t(1000));
  CHECK(fs::exists(plat::fromUtf8(t.find("file")->asString())));
  Json ring = c.call("ring.open", params(R"({"name":"test"})"));
  CHECK_EQ(ring.find("stride")->asInt(), int64_t(32));
  CHECK_CODE(c.call("table.open", params(R"({"name":"none"})")), RpcError, "no_table");
  CHECK_CODE(c.call("ring.open", params(R"({"name":"none"})")), RpcError, "no_ring");
  c.close();

  std::string out = r.cli({"set", "x", "notjson"}, code);
  CHECK_EQ(code, 2);
  r.cli({"bogus"}, code);
  CHECK_EQ(code, 2);
  r.cli({"state", "get", "nope"}, code);
  CHECK_EQ(code, 1);

  r.ok({"shutdown"});
  int exit = -1;
  CHECK(plat::waitProc(r.core, 5000, exit));
  CHECK_EQ(exit, 0);
  r.running = false;
  CHECK(!fs::exists(r.path / ".keel" / "local" / "core.json"));
  std::string scene;
  CHECK(readFile(r.path / "scene.json", scene)); // flushed on the way out
  CHECK(scene.find("\"engine_heat\": 0.75") != std::string::npos);
  r.cli({"state", "digest"}, code);
  CHECK_EQ(code, 3);
}

int main(int argc, char** argv) {
  std::map<std::string, std::function<void()>> cases = {
    {"digest_two_clients", digest_two_clients}, {"broadcast", broadcast}, {"bad_token", bad_token},
    {"hello_required", hello_required}, {"second_core_refused", second_core_refused}, {"stale_takeover", stale_takeover},
    {"crash_recovery", crash_recovery}, {"core_json_private", core_json_private}, {"rpc_1000", rpc_1000},
    {"cli_end_to_end", cli_end_to_end}};
  if (argc != 5 || !cases.count(argv[1])) { fprintf(stderr, "usage: test_e2e <case> <keel-core> <keel> <fixture>\n"); return 2; }
  coreBin = argv[2];
  cliBin = argv[3];
  fixture = argv[4];
  plat::netInit();
  try {
    cases[argv[1]]();
  } catch (const std::exception& e) {
    fprintf(stderr, "FAIL %s: %s\n", argv[1], e.what());
    return 1;
  }
  return 0;
}
