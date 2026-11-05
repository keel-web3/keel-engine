// Write a complete file before replacing its destination. Used by capture pictures, summaries and play tapes.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32)
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#endif

namespace keel::platform {
inline bool write_atomic(const std::filesystem::path& destination, std::string_view bytes, std::string& why) {
#if defined(_WIN32)
  (void)destination, (void)bytes;
  why = "atomic capture files are not supported on this host";
  return false;
#else
  const std::string pattern = destination.string() + ".tmp.XXXXXX";
  std::vector<char> path(pattern.begin(), pattern.end());
  path.push_back(0);
  int fd = mkstemp(path.data());
  if (fd < 0) { why = std::strerror(errno); return false; }
  const auto fail = [&](const std::string& error) {
    if (fd >= 0) close(fd);
    std::remove(path.data());
    why = error;
    return false;
  };
  std::size_t at = 0;
  while (at < bytes.size()) {
    const ssize_t n = write(fd, bytes.data() + at, bytes.size() - at);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return fail(n < 0 ? std::strerror(errno) : "short write");
    at += std::size_t(n);
  }
  if (close(fd) != 0) { fd = -1; return fail(std::strerror(errno)); }
  fd = -1;
  std::error_code ec;
  std::filesystem::rename(path.data(), destination, ec);
  if (ec) return fail(ec.message());
  return true;
#endif
}
}  // namespace keel::platform
