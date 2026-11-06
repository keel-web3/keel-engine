#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

// Publish only a complete recording and never replace an existing path.
inline std::string replay_export(const std::filesystem::path& destination, const std::string& text) {
  const std::string pattern = destination.string() + ".tmp.XXXXXX";
  std::vector<char> temp(pattern.begin(), pattern.end());
  temp.push_back(0);
  int fd = mkstemp(temp.data());
  if (fd < 0) return std::strerror(errno);
  const auto fail = [&](const std::string& why) {
    if (fd >= 0) close(fd);
    std::remove(temp.data());
    return why;
  };
  for (std::size_t at = 0; at < text.size();) {
    const ssize_t n = write(fd, text.data() + at, text.size() - at);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return fail(n < 0 ? std::strerror(errno) : "short write");
    at += std::size_t(n);
  }
  if (close(fd) != 0) { fd = -1; return fail(std::strerror(errno)); }
  fd = -1;
  if (link(temp.data(), destination.c_str()) != 0) return fail(std::strerror(errno));
  std::remove(temp.data());
  return {};
}
