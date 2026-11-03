// Smallest possible test harness: each case is a function, a failed CHECK throws. [private]
#pragma once
#include "platform.hpp"
#include <cstdio>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>

#define CHECK(cond) do { if (!(cond)) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #cond); } while (0)
#define CHECK_EQ(a, b) do { auto va = (a); decltype(va) vb = (b); if (!(va == vb)) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #a " != " #b); } while (0)
#define CHECK_CODE(expr, Err, want) do { bool threw = false; try { expr; } catch (const Err& e) { threw = true; if (e.code != want) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": got " + e.code); } CHECK(threw); } while (0)

/** A folder that removes itself. */
struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const std::string& name) {
    path = std::filesystem::temp_directory_path() / ("keel-core-" + name + "-" + std::to_string(plat::currentPid()));
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
  }
  ~TempDir() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};
