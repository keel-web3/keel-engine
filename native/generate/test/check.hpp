// A small test runner: named tests, one line each, so a gate can cite a name and a result.
#pragma once

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/generate/error.hpp"

namespace keel::generate::test {

struct Case {
  std::string name;
  std::function<void()> run;
};
inline std::vector<Case>& cases() {
  static std::vector<Case> list;
  return list;
}
struct Add {
  Add(std::string name, std::function<void()> run) { cases().push_back({std::move(name), std::move(run)}); }
};

#define CASE_JOIN2(a, b) a##b
#define CASE_JOIN(a, b) CASE_JOIN2(a, b)
#define CASE(name) static const ::keel::generate::test::Add CASE_JOIN(add_, __LINE__)(name, []()

inline void require(bool ok, const char* what, int line) {
  if (!ok) throw std::runtime_error(std::string("line ") + std::to_string(line) + ": " + what);
}
#define REQUIRE(x) ::keel::generate::test::require((x), #x, __LINE__)

/** Runs `work` and passes when it throws this code. */
template <class Work>
void refuses(const char* code, Work&& work) {
  try {
    work();
  } catch (const Error& e) {
    if (e.code() != code) throw std::runtime_error(std::string("wanted ") + code + ", got " + e.what());
    return;
  }
  throw std::runtime_error(std::string("wanted ") + code + ", and nothing was refused");
}

}  // namespace keel::generate::test
