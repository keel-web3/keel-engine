#include <cstdio>
#include <fstream>
#include <sstream>
#include "format.hpp"
#include "parser.hpp"
using namespace molten;
int main(int argc, char** argv) {
  for (int i = 1; i < argc; i += 1) {
    std::ifstream f(argv[i]);
    std::stringstream b;
    b << f.rdbuf();
    Diagnostics d;
    auto m = parse_module(b.str(), 0, d);
    if (!m) { for (auto& x : d.all()) printf("%s:%d:%d %s %s\n", argv[i], x.span.line, x.span.col, catalog_entry(x.code).name, x.message.c_str()); continue; }
    std::string o = format_module(*m);
    printf("%s: parsed, fmt %s\n", argv[i], o == b.str() ? "same" : "differs");
    if (o != b.str()) { std::ofstream("/tmp/claude-501/fmt.out") << o; }
  }
}
