// keel: thin command-line client for a running Core. [private]
#include "client.hpp"
#include "engine.hpp"
#include "platform.hpp"
#include <cstdio>
#include <iostream>
#include <iterator>

namespace fs = std::filesystem;

static const char* kUsage =
  "usage: keel [--project dir] [--actor a] [--json] <command>\n"
  "  state get [path]            state digest\n"
  "  set <path> <json>           undo [--actor a]            redo\n"
  "  history [--limit n]\n"
  "  layout list                 layout get <name>\n"
  "  layout save <name> <json>   layout delete <name>        (json may be - for stdin)\n"
  "  table page <name> <from> <count>\n"
  "  shutdown\n";

static int usage() {
  fputs(kUsage, stderr);
  return 2;
}

static fs::path findProject() {
  std::error_code ec;
  fs::path p = fs::current_path(ec);
  for (fs::path q = p;; q = q.parent_path()) {
    if (fs::exists(q / ".keel" / "local" / "core.json", ec)) return q;
    if (q == q.parent_path()) return p;
  }
}

static bool number(const std::string& s, int64_t& out) {
  Json j;
  if (!Json::parse(s, j) || !j.isInt()) return false;
  out = j.asInt();
  return true;
}

static std::string ids(const Json& a) {
  std::string s;
  for (auto& v : a.asArray()) s += (s.empty() ? "" : " ") + v.dump();
  return s;
}

static void printHistory(const Json& ops) {
  for (auto& o : ops.asArray()) {
    auto text = [&](const char* k) { auto v = o.find(k); return v ? v->dump() : std::string("(none)"); };
    std::string note;
    if (auto v = o.find("undoes")) note = "  undo of " + v->dump();
    if (auto v = o.find("redoes")) note = "  redo of " + v->dump();
    printf("%-6s %-12s %s  %s -> %s%s\n", o.find("id")->dump().c_str(), o.find("actor")->asString().c_str(),
           o.find("path")->asString().c_str(), text("before").c_str(), text("after").c_str(), note.c_str());
  }
}

int main(int argc, char** argv) {
  plat::binaryStdout();
  auto all = plat::utf8Args(argc, argv);
  std::vector<std::string> a;
  std::string actor = "cli", project;
  bool json = false;
  int64_t limit = 20;
  for (size_t i = 1; i < all.size(); i++) {
    const std::string& s = all[i];
    bool more = i + 1 < all.size();
    if (s == "--json") json = true;
    else if (s == "--actor" && more) actor = all[++i];
    else if (s == "--project" && more) project = all[++i];
    else if (s == "--limit" && more) { if (!number(all[++i], limit) || limit < 0) return usage(); }
    else if (s == "--help" || s == "-h") { fputs(kUsage, stdout); return 0; }
    else if (s.rfind("--", 0) == 0) return usage();
    else a.push_back(s);
  }
  if (a.empty() || actor.empty()) return usage();

  // Work out the call first, so bad usage never needs a running Core.
  std::string method;
  Json params = Json(Json::Object{});
  auto jsonArg = [&](const std::string& text, Json& out) {
    std::string t = text, err;
    if (t == "-") t.assign(std::istreambuf_iterator<char>(std::cin), {});
    if (Json::parse(t, out, &err)) return true;
    fprintf(stderr, "keel: that value isn't JSON: %s\n", err.c_str());
    return false;
  };
  const std::string& c = a[0];
  size_t n = a.size();
  if (c == "state" && n >= 2 && a[1] == "get" && n <= 3) {
    method = "state.get";
    if (n == 3) params["path"] = a[2];
  } else if (c == "state" && n == 2 && a[1] == "digest") method = "state.digest";
  else if (c == "set" && n == 3) {
    Json v;
    if (!jsonArg(a[2], v)) return 2;
    method = "op.set";
    params["path"] = a[1];
    params["value"] = std::move(v);
  } else if (c == "undo" && n == 1) method = "history.undo";
  else if (c == "redo" && n == 1) method = "history.redo";
  else if (c == "history" && n == 1) {
    method = "history.list";
    params["limit"] = limit;
  } else if (c == "layout" && n == 2 && a[1] == "list") method = "layout.list";
  else if (c == "layout" && n == 3 && (a[1] == "get" || a[1] == "delete")) {
    method = "layout." + a[1];
    params["name"] = a[2];
  } else if (c == "layout" && n == 4 && a[1] == "save") {
    Json v;
    if (!jsonArg(a[3], v)) return 2;
    method = "layout.save";
    params["name"] = a[2];
    params["layout"] = std::move(v);
  } else if (c == "table" && n == 5 && a[1] == "page") {
    int64_t from, count;
    if (!number(a[3], from) || !number(a[4], count)) return usage();
    method = "table.page";
    params["name"] = a[2];
    params["from"] = from;
    params["count"] = count;
  } else if (c == "shutdown" && n == 1) method = "core.shutdown";
  else return usage();

  try {
    fs::path dir = project.empty() ? findProject() : plat::fromUtf8(project);
    CoreInfo info = readCoreInfo(dir);
    Client client;
    client.connect(info.port, info.token, actor, "keel cli");
    Json r = client.call(method, std::move(params));
    if (json) { puts(r.dump().c_str()); return 0; }
    if (method == "state.get") puts(r.pretty().c_str());
    else if (method == "state.digest") printf("%s  head %lld\n", r.find("digest")->asString().c_str(), (long long)r.find("head")->asInt());
    else if (method == "op.set") printf("op %lld\n", (long long)r.find("op")->find("id")->asInt());
    else if (method == "history.undo" || method == "history.redo") {
      bool undo = method == "history.undo";
      auto& conflicts = *r.find("conflicts");
      printf("%s: %s\n", undo ? "undone" : "redone", ids(*r.find(undo ? "undone" : "redone")).c_str());
      if (!conflicts.asArray().empty()) printf("conflicts: %s\n", ids(conflicts).c_str());
    }
    else if (method == "history.list") printHistory(*r.find("ops"));
    else if (method == "layout.list") { for (auto& v : r.find("names")->asArray()) puts(v.asString().c_str()); }
    else if (method == "layout.get") puts(r.find("layout")->pretty().c_str());
    else if (method == "table.page") { for (auto& row : r.find("rows")->asArray()) puts(row.dump().c_str()); }
    else if (method == "core.shutdown") puts("Core is shutting down");
    else puts("ok");
    return 0;
  } catch (const RpcError& e) {
    fprintf(stderr, "keel: %s (%s)\n", e.what(), e.code.c_str());
    return e.code == "no_core" || e.code == "closed" ? 3 : 1;
  }
}
