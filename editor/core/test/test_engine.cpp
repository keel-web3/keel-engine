// Engine, JSON, SHA-256, table and ring tests, without sockets. [private]
#include "check.hpp"
#include "engine.hpp"
#include "fastdata.hpp"
#include "sha256.hpp"
#include <chrono>
#include <cstring>
#include <functional>

namespace fs = std::filesystem;

static const char* kScene = R"({"objects":{"ship":{"engine_heat":0.6,"speed_cap":600,"tags":["a"]},"earth":{"name":"Earth"}}})";

static void writeText(const fs::path& p, const std::string& s) {
  fs::create_directories(p.parent_path());
  atomicWrite(p, s);
}

struct Project : TempDir {
  explicit Project(const std::string& n, const char* scene = kScene) : TempDir(n) { writeText(path / "scene.json", scene); }
  fs::path log() const { return path / ".keel" / "local" / "ops.jsonl"; }
};

static Json j(const char* text) { Json v; CHECK(Json::parse(text, v)); return v; }

static void json_sha() {
  CHECK_EQ(sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(sha256Hex(std::string(1000000, 'a')), std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
  CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  CHECK_EQ(j("0.6").dump(), std::string("0.6"));
  CHECK_EQ(j("1.0").dump(), std::string("1"));
  CHECK_EQ(j("1e2").dump(), std::string("100"));
  CHECK_EQ(j("-0.0").dump(), std::string("0"));
  CHECK_EQ(j("9007199254740993").dump(), std::string("9007199254740993"));
  CHECK_EQ(j("1e300").dump(), std::string("1e+300"));
  CHECK_EQ(j("0.1").asDouble() + j("0.2").asDouble(), 0.1 + 0.2);
  const char* escaped = R"("\ud83d\ude00é\n")"; // outside the macro: MSVC reads \u inside a stringized argument
  CHECK_EQ(j(escaped).dump(), std::string("\"\xF0\x9F\x98\x80\xC3\xA9\\n\""));
  CHECK_EQ(j(R"("\u0001")").dump(), std::string("\"\\u0001\""));
  Json v;
  for (const char* bad : {"", "{", "[1,]", "{\"a\":1,}", "01", "1e", "nul", "\"\\" "ud800\"", "\"\xC0\x80\"", "\"\xFF\"",
                          "{\"a\":1,\"a\":2}", "1e999", "1 2", "\"\t\""})
    CHECK(!Json::parse(bad, v));
  CHECK(!Json::parse(std::string(5000, '['), v));
}

static void digest_order() {
  Project a("order-a", R"({"b":1,"a":{"y":[1,2],"x":0.5}})"), b("order-b", R"({ "a": {"x":0.50, "y":[1.0, 2]},  "b": 1.0 })");
  Engine ea(a.path), eb(b.path);
  ea.open();
  eb.open();
  CHECK_EQ(ea.digest(), eb.digest());
  ea.set("a/z", 1, "x");
  ea.set("a/w", 2, "x");
  eb.set("a/w", 2, "x");
  eb.set("a/z", 1, "x");
  CHECK_EQ(ea.digest(), eb.digest()); // same document, different order of arrival
  ea.set("a/w", 3, "x");
  CHECK(ea.digest() != eb.digest());
}

static void paths() {
  Project p("paths");
  Engine e(p.path);
  e.open();
  CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.6));
  CHECK_CODE(e.get("objects/nope"), CoreError, "no_path");
  CHECK_CODE(e.get("objects/ship/tags/0"), CoreError, "no_path"); // arrays hold no keys
  CHECK_CODE(e.get("/objects"), CoreError, "bad_path");
  CHECK_CODE(e.set("objects//ship", 1, "a"), CoreError, "bad_path");
  CHECK_CODE(e.set("", 1, "a"), CoreError, "bad_path");
  CHECK_CODE(e.set("objects/new/deep", 1, "a"), CoreError, "no_path");
  CHECK_CODE(e.set("objects/ship/engine_heat/x", 1, "a"), CoreError, "no_path");
  CHECK_CODE(e.erase("objects/nope", "a"), CoreError, "no_path");
  CHECK_EQ(e.opCount(), size_t(0));
  e.set("objects/new", Json(Json::Object{}), "a");
  e.set("objects/new/deep", Json(), "a"); // null is a value, not absence
  CHECK(e.get("objects/new/deep").isNull());
  CHECK(e.undo("a").conflicts.empty());
  CHECK_CODE(e.get("objects/new/deep"), CoreError, "no_path");
  CHECK(!safeName("../x"));
  CHECK(!safeName("a/b"));
  CHECK(!safeName("CON"));
  CHECK(!safeName(".hidden"));
  CHECK(safeName("Default layout-2"));
}

static void branch_after_undo() {
  Project p("branch");
  Engine e(p.path);
  e.open();
  std::string h0 = e.digest();
  Op a = e.set("objects/ship/speed_cap", 700, "you");
  std::string h1 = e.digest();
  Op b = e.set("objects/ship/speed_cap", 800, "you");
  CHECK_EQ(e.heads().size(), size_t(1));
  auto r = e.undo("you");
  CHECK_EQ(r.done, std::vector<int64_t>{b.id});
  CHECK_EQ(e.head(), a.id); // head went back
  CHECK_EQ(e.digest(), h1);
  CHECK_EQ(r.ops[0].undoes, b.id);
  CHECK_EQ(r.ops[0].parent, b.id); // and the inverse was written, so history keeps it
  Op c = e.set("objects/ship/speed_cap", 900, "you");
  CHECK_EQ(c.parent, a.id); // branched from where head went
  auto heads = e.heads();
  CHECK_EQ(heads.size(), size_t(2));
  CHECK_EQ(heads[0], r.ops[0].id);
  CHECK_EQ(heads[1], c.id);
  CHECK_EQ(e.opCount(), size_t(4)); // nothing truncated
  CHECK_CODE(e.redo("you"), CoreError, "nothing_to_redo"); // the new op ended redo
  e.undo("you");
  e.undo("you");
  CHECK_EQ(e.head(), int64_t(0));
  CHECK_EQ(e.digest(), h0);
}

static void own_ops_only() {
  Project p("own");
  Engine e(p.path);
  e.open();
  Op a = e.set("objects/ship/speed_cap", 700, "you");
  Op b = e.set("objects/ship/engine_heat", 0.9, "agent:art");
  Op c = e.set("objects/earth/name", "Mars", "you");
  auto r = e.undo("agent:art"); // not at the top: goes on as a step of its own
  CHECK_EQ(r.done, std::vector<int64_t>{b.id});
  CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.6));
  CHECK_EQ(e.get("objects/earth/name"), Json("Mars"));
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(700));
  CHECK_EQ(e.head(), r.ops[0].id);
  CHECK_CODE(e.undo("agent:art"), CoreError, "nothing_to_undo");
  CHECK_CODE(e.undo("nobody"), CoreError, "nothing_to_undo");
  CHECK_EQ(e.undo("you").done, std::vector<int64_t>{c.id}); // newest first
  CHECK_EQ(e.undo("you").done, std::vector<int64_t>{a.id});
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(600));
}

static void conflict() {
  Project p("conflict");
  Engine e(p.path);
  e.open();
  Op first = e.set("objects/earth/name", "Terra", "you");
  Op mine = e.set("objects/ship/engine_heat", 0.75, "you");
  Op theirs = e.set("objects/ship/engine_heat", 0.9, "agent:art");
  std::string d = e.digest();
  size_t n = e.opCount();
  auto r = e.undo("you");
  CHECK(r.done.empty());
  CHECK_EQ(r.conflicts, std::vector<int64_t>{mine.id});
  CHECK_EQ(e.digest(), d); // nothing changed
  CHECK_EQ(e.opCount(), n);
  CHECK_EQ(e.undo("you").done, std::vector<int64_t>{first.id}); // and the actor isn't stuck behind it
  CHECK_EQ(e.undo("agent:art").done, std::vector<int64_t>{theirs.id}); // the other actor's own op is clean
  CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.75));
  CHECK_EQ(e.get("objects/earth/name"), Json("Earth"));

  // A group with one conflicting op stays whole.
  int64_t g = e.groupBegin("tune", "you");
  Op g1 = e.set("objects/ship/speed_cap", 1, "you", g);
  Op g2 = e.set("objects/earth/name", "G", "you", g);
  e.groupEnd(g, "you");
  e.set("objects/earth/name", "H", "agent:art");
  r = e.undo("you");
  CHECK(r.done.empty());
  CHECK_EQ(r.conflicts, std::vector<int64_t>{g2.id});
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(1));
  (void)g1;
}

static void conflict_prefix() {
  Project p("prefix");
  Engine e(p.path);
  e.open();
  // Theirs replaced the object mine wrote into: same data, shorter path.
  Op mine = e.set("objects/ship/engine_heat", 0.75, "you");
  e.erase("objects/ship", "agent:art");
  CHECK_EQ(e.undo("you").conflicts, std::vector<int64_t>{mine.id});
  e.undo("agent:art");
  // Mine replaced the object theirs then wrote into: longer path.
  Op whole = e.set("objects/earth", j(R"({"name":"Mars"})"), "you");
  e.set("objects/earth/name", "Venus", "agent:art");
  CHECK_EQ(e.undo("you").conflicts, std::vector<int64_t>{whole.id});
  // A sibling isn't a conflict, nor is a key that merely starts the same.
  Op a = e.set("objects/ship/speed_cap", 1, "you");
  e.set("objects/ship/speed_cap_max", 2, "agent:art");
  e.set("objects/ship/speed", 3, "agent:art");
  CHECK_EQ(e.undo("you").done, std::vector<int64_t>{a.id});
  // An undone op no longer counts against an older one.
  Op older = e.set("objects/ship/speed_cap", 5, "you");
  e.set("objects/ship/speed_cap", 6, "agent:art");
  e.undo("agent:art");
  CHECK_EQ(e.undo("you").done, std::vector<int64_t>{older.id});
}

static void group_undo() {
  Project p("group");
  Engine e(p.path);
  e.open();
  std::string d0 = e.digest();
  int64_t g = e.groupBegin("Retune", "you", 7);
  Op a = e.set("objects/ship/speed_cap", 700, "you", g, 7);
  Op other = e.set("objects/earth/name", "Terra", "agent:art"); // interleaved, in no group
  Op b = e.set("objects/ship/engine_heat", 0.9, "you", g, 7);
  Op c = e.erase("objects/ship/tags", "you", g, 7);
  CHECK_EQ(c.label, std::string("Retune"));
  CHECK_CODE(e.set("objects/ship/x", 1, "agent:art", g, 8), CoreError, "bad_group");
  CHECK_EQ(e.groupEnd(g, "you", 7), int64_t(3));
  CHECK_CODE(e.groupEnd(g, "you", 7), CoreError, "no_group");
  CHECK_CODE(e.set("objects/ship/x", 1, "you", g, 7), CoreError, "no_group");
  auto r = e.undo("you");
  CHECK_EQ(r.done, (std::vector<int64_t>{c.id, b.id, a.id})); // all of it, newest first
  CHECK_EQ(r.ops.size(), size_t(3));
  CHECK_EQ(r.ops[0].batch, int64_t(2));
  CHECK_EQ(r.ops[2].batch, int64_t(0));
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(600));
  CHECK_EQ(e.get("objects/ship/tags"), j(R"(["a"])"));
  CHECK_EQ(e.get("objects/earth/name"), Json("Terra"));
  auto rr = e.redo("you");
  CHECK_EQ(rr.done.size(), size_t(3));
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(700));
  CHECK_CODE(e.get("objects/ship/tags"), CoreError, "no_path");
  e.undo("you"); // the replayed copies undo as one too
  CHECK_EQ(e.get("objects/ship/speed_cap"), Json(600));
  e.undo("agent:art");
  CHECK_EQ(e.digest(), d0);
  (void)other;
}

static void redo() {
  Project p("redo");
  Engine e(p.path);
  e.open();
  std::string d0 = e.digest();
  Op a = e.set("objects/ship/speed_cap", 700, "you");
  std::string d1 = e.digest();
  Op b = e.set("objects/ship/engine_heat", 0.9, "you");
  std::string d2 = e.digest();
  CHECK_CODE(e.redo("you"), CoreError, "nothing_to_redo");
  e.undo("you");
  e.undo("you");
  CHECK_EQ(e.digest(), d0);
  auto r = e.redo("you");
  CHECK_EQ(r.done, std::vector<int64_t>{a.id});
  CHECK_EQ(e.head(), a.id); // head went forward onto the original
  CHECK_EQ(e.digest(), d1);
  e.redo("you");
  CHECK_EQ(e.head(), b.id);
  CHECK_EQ(e.digest(), d2);
  CHECK_EQ(e.heads().size(), size_t(1)); // going back and forth makes no branches
  // Undo and redo again after a replay.
  e.undo("you");
  e.redo("you");
  CHECK_EQ(e.digest(), d2);
  // Another actor's work above doesn't stop redo, but its own new op does.
  e.undo("you");
  e.set("objects/earth/name", "Terra", "agent:art");
  CHECK_EQ(e.redo("you").done, std::vector<int64_t>{b.id});
  CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.9));
  e.undo("you");
  e.set("objects/ship/speed_cap", 1, "you");
  CHECK_CODE(e.redo("you"), CoreError, "nothing_to_redo");
  // Redo over another actor's change is a conflict, the same as undo.
  Op m = e.set("objects/ship/engine_heat", 0.1, "you");
  e.undo("you");
  e.set("objects/ship/engine_heat", 0.2, "agent:art");
  auto c = e.redo("you");
  CHECK(c.done.empty());
  CHECK_EQ(c.conflicts, std::vector<int64_t>{m.id});
  CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.2));
}

static void roundtrip_1000() {
  Project p("roundtrip");
  Engine f(p.path);
  f.open();
  std::string d0 = f.digest();
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; i++) f.set("objects/ship/k" + std::to_string(i % 10), i, "you");
  auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; i++) f.undo("you");
  auto t2 = std::chrono::steady_clock::now();
  CHECK_EQ(f.digest(), d0);
  CHECK_EQ(f.head(), int64_t(0));
  for (int i = 0; i < 1000; i++) f.redo("you");
  for (int i = 0; i < 1000; i++) f.undo("you");
  CHECK_EQ(f.digest(), d0);
  CHECK_EQ(f.opCount(), size_t(4000));
  auto ms = [](auto a, auto b) { return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
  printf("1000 ops %lld ms, 1000 undos %lld ms\n", ms(t0, t1), ms(t1, t2));
  CHECK(ms(t0, t2) < 20000);
}

static void torn_log() {
  Project p("torn");
  std::string want;
  int64_t head;
  {
    Engine e(p.path);
    e.open();
    e.set("objects/ship/speed_cap", 700, "you");
    e.set("objects/ship/engine_heat", 0.9, "you");
    want = e.digest();
    head = e.head();
    // No close: scene.json is still the old file, like a crash before the debounce.
  }
  std::string text;
  CHECK(readFile(p.path / "scene.json", text));
  CHECK(text.find("0.6") != std::string::npos);
  std::string good;
  CHECK(readFile(p.log(), good));
  writeText(p.log(), good + R"({"id":3,"parent":2,"actor":"you","gro)"); // a cut-off write
  {
    Engine e(p.path);
    e.open();
    CHECK_EQ(e.digest(), want);
    CHECK_EQ(e.head(), head);
    CHECK_EQ(e.opCount(), size_t(2));
    CHECK(readFile(p.log(), text));
    CHECK_EQ(text, good); // the torn bytes are gone from the file
    e.undo("you"); // undo stacks came back too
    CHECK_EQ(e.get("objects/ship/engine_heat"), Json(0.6));
  }
  { Engine e(p.path); e.open(); CHECK_EQ(e.get("objects/ship/speed_cap"), Json(700)); e.close(); }

  // A complete line of junk at the end is torn too; in the middle it's damage, and Core won't guess.
  Project q("torn2");
  { Engine e(q.path); e.open(); e.set("a", 1, "you"); e.set("b", 2, "you"); }
  CHECK(readFile(q.log(), good));
  writeText(q.log(), good + "{junk\n");
  { Engine e(q.path); e.open(); CHECK_EQ(e.opCount(), size_t(2)); }
  writeText(q.log(), "{junk\n" + good);
  { Engine e(q.path); bool threw = false; try { e.open(); } catch (const std::runtime_error&) { threw = true; } CHECK(threw); }
}

static void torn_batch() {
  Project p("batch");
  std::string d0, withGroup;
  {
    Engine e(p.path);
    e.open();
    d0 = e.digest();
    int64_t g = e.groupBegin("x", "you");
    e.set("objects/ship/speed_cap", 1, "you", g);
    e.set("objects/ship/engine_heat", 2, "you", g);
    e.set("objects/earth/name", "n", "you", g);
    e.groupEnd(g, "you");
    withGroup = e.digest();
    e.undo("you");
    CHECK_EQ(e.digest(), d0);
    e.close();
  }
  // Keep only the first two of the three inverse lines: the undo was never announced, so it never happened.
  std::string text;
  CHECK(readFile(p.log(), text));
  size_t cut = text.rfind('\n', text.size() - 2) + 1;
  writeText(p.log(), text.substr(0, cut));
  {
    Engine e(p.path);
    e.open();
    CHECK_EQ(e.opCount(), size_t(3));
    CHECK_EQ(e.digest(), withGroup);
    e.undo("you");
    CHECK_EQ(e.digest(), d0);
    e.close();
  }
}

static void restart_keeps_history() {
  Project p("restart");
  std::string d0, d1;
  {
    Engine e(p.path);
    e.open();
    d0 = e.digest();
    e.set("objects/ship/speed_cap", 700, "you");
    e.set("objects/ship/engine_heat", 0.9, "you");
    d1 = e.digest();
    e.undo("you");
    e.close();
  }
  std::string text;
  CHECK(readFile(p.path / "scene.json", text));
  CHECK(text.find("\n  \"objects\"") != std::string::npos); // formatted
  CHECK(text.find("700") != std::string::npos);
  CHECK(readFile(p.path / ".gitignore", text));
  CHECK(text.find(".keel/local/") != std::string::npos);
  {
    Engine e(p.path);
    e.open();
    CHECK_EQ(e.opCount(), size_t(3));
    e.redo("you");
    CHECK_EQ(e.digest(), d1);
    e.undo("you");
    e.undo("you");
    CHECK_EQ(e.digest(), d0);
    e.close();
  }
  CHECK(readFile(p.path / ".gitignore", text));
  CHECK_EQ(text.find(".keel/local/"), text.rfind(".keel/local/")); // added once
}

static void external_edit() {
  Project p("external");
  { Engine e(p.path); e.open(); e.set("objects/ship/speed_cap", 700, "you"); e.close(); }
  std::string text;
  CHECK(readFile(p.path / "scene.json", text)); // Reformatting alone isn't an edit.
  writeText(p.path / "scene.json", j(text.c_str()).dump());
  { Engine e(p.path); e.open(); CHECK_EQ(e.opCount(), size_t(1)); e.close(); }
  writeText(p.path / "scene.json", R"({"objects":{"pulled":true}})");
  Engine e(p.path);
  e.open();
  CHECK_EQ(e.get("objects/pulled"), Json(true)); // their file wins
  CHECK_EQ(e.opCount(), size_t(0));
  CHECK_EQ(e.head(), int64_t(0));
  int kept = 0;
  for (auto& f : fs::directory_iterator(p.path / ".keel" / "local"))
    if (f.path().filename().string().rfind("ops.1", 0) == 0) kept++;
  CHECK_EQ(kept, 1);
}

static void debounce() {
  Project p("debounce");
  Engine e(p.path);
  e.open();
  CHECK_EQ(e.sceneDue(), int64_t(0));
  e.set("objects/ship/speed_cap", 700, "you");
  int64_t due = e.sceneDue();
  CHECK(due > Engine::nowMs() - 1000);
  for (int i = 0; i < 50; i++) e.set("objects/ship/speed_cap", i, "you");
  CHECK_EQ(e.sceneDue(), due); // later ops don't push it back, or a steady stream would never save
  std::string text;
  CHECK(readFile(p.path / "scene.json", text));
  CHECK(text.find("700") == std::string::npos);
  e.flushScene();
  CHECK_EQ(e.sceneDue(), int64_t(0));
  CHECK(readFile(p.path / "scene.json", text));
  CHECK(text.find("\"speed_cap\": 49") != std::string::npos);
}

static void table() {
  TempDir d("table");
  fs::path file = d.path / "t.table";
  std::vector<std::string> names{"Pirate", "", "\xC3\xA9t\xC3\xA9"};
  TableWriter t(3);
  t.addI64("id", {7, 8, 9});
  t.addF64("x", {0.5, 1.5, 2.5});
  t.addI32("hp", {-1, 0, 1});
  t.addF32("f", {0.25f, 0.5f, 0.75f});
  t.addUtf8("name", names);
  t.write(file);

  Json h = readTableHeader(file);
  CHECK_EQ(h.find("rows")->asInt(), int64_t(3));
  std::string bytes;
  CHECK(readFile(file, bytes));
  auto& cols = h.find("columns")->asArray();
  CHECK_EQ(cols.size(), size_t(5));
  for (auto& c : cols) CHECK_EQ(c.find("offset")->asInt() % 64, int64_t(0));
  // Arrow layout, checked from the raw bytes: packed values, then i32 offsets (n + 1) and UTF-8.
  int64_t id[3];
  memcpy(id, bytes.data() + cols[0].find("offset")->asInt(), sizeof id);
  CHECK_EQ(id[2], int64_t(9));
  int32_t off[4];
  memcpy(off, bytes.data() + cols[4].find("offset")->asInt(), sizeof off);
  CHECK_EQ(off[0], 0);
  CHECK_EQ(off[1], 6);
  CHECK_EQ(off[2], 6);
  CHECK_EQ(off[3], 11);
  CHECK_EQ(bytes.substr(size_t(cols[4].find("data_offset")->asInt()), 6), std::string("Pirate"));

  Json rows = readTableRows(file, 1, 10);
  CHECK_EQ(rows.asArray().size(), size_t(2));
  CHECK_EQ(rows.asArray()[1], j(R"({"id":9,"x":2.5,"hp":1,"f":0.75,"name":"été"})"));
  CHECK(readTableRows(file, 3, 5).asArray().empty());
  TableWriter bad(2);
  CHECK_CODE(bad.addI32("x", {1}), CoreError, "bad_table");
  CHECK_CODE(readTableHeader(d.path / "none"), CoreError, "no_table");

  // A long header still ends before the first column.
  TableWriter wide(1);
  for (int i = 0; i < 40; i++) wide.addI32("column_with_a_long_name_" + std::to_string(i), {i});
  wide.write(file);
  rows = readTableRows(file, 0, 1);
  CHECK_EQ(*rows.asArray()[0].find("column_with_a_long_name_39"), Json(39));
}

static void ring() {
  TempDir d("ring");
  fs::path file = d.path / "t.ring";
  {
    RingWriter r(file, 4, 16);
    for (uint64_t i = 0; i < 6; i++) r.push(&i, sizeof i);
    std::string bytes;
    CHECK(readFile(file, bytes)); // through the file, the way the shell reads it
    CHECK_EQ(bytes.size(), size_t(64 + 4 * 16));
    uint64_t h[8];
    memcpy(h, bytes.data(), sizeof h);
    CHECK_EQ(h[0], uint64_t(6));
    CHECK_EQ(h[1], uint64_t(4));
    CHECK_EQ(h[2], uint64_t(16));
    for (int k = 3; k < 8; k++) CHECK_EQ(h[k], uint64_t(0));
    uint64_t slot;
    memcpy(&slot, bytes.data() + 64 + 1 * 16, 8); // index 5 lands in slot 1
    CHECK_EQ(slot, uint64_t(5));
    memcpy(&slot, bytes.data() + 64 + 2 * 16, 8);
    CHECK_EQ(slot, uint64_t(2));
    char big[64];
    memset(big, 7, sizeof big);
    r.push(big, sizeof big); // clipped to stride, so it can't run into the next slot
    CHECK(readFile(file, bytes));
    CHECK_EQ(bytes[64 + 2 * 16 + 15], char(7));
    CHECK_EQ(bytes[64 + 3 * 16], char(3));
  }
}

int main(int argc, char** argv) {
  std::map<std::string, std::function<void()>> cases = {
    {"json_sha", json_sha}, {"digest_order", digest_order}, {"paths", paths}, {"branch_after_undo", branch_after_undo},
    {"own_ops_only", own_ops_only}, {"conflict", conflict}, {"conflict_prefix", conflict_prefix}, {"group_undo", group_undo},
    {"redo", redo}, {"roundtrip_1000", roundtrip_1000}, {"torn_log", torn_log}, {"torn_batch", torn_batch},
    {"restart_keeps_history", restart_keeps_history}, {"external_edit", external_edit}, {"debounce", debounce},
    {"table", table}, {"ring", ring}};
  if (argc != 2 || !cases.count(argv[1])) { fprintf(stderr, "unknown case\n"); return 2; }
  try {
    cases[argv[1]]();
  } catch (const std::exception& e) {
    fprintf(stderr, "FAIL %s: %s\n", argv[1], e.what());
    return 1;
  }
  return 0;
}
