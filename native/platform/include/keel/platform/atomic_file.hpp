// Write a complete file before replacing its destination. Used by capture pictures, summaries and play tapes.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <limits>
#include <system_error>
#else
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#endif

namespace keel::platform {
inline bool write_atomic(const std::filesystem::path& destination, std::string_view bytes, std::string& why) {
#if defined(_WIN32)
  static std::atomic<unsigned long long> serial{0};
  std::filesystem::path temp;
  HANDLE file = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 128; ++attempt) {
    temp = destination;
    temp += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(serial.fetch_add(1));
    file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) break;
    if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS) {
      why = std::system_category().message(int(GetLastError()));
      return false;
    }
  }
  if (file == INVALID_HANDLE_VALUE) { why = "could not reserve a temporary file"; return false; }
  const auto fail = [&](DWORD error) {
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    DeleteFileW(temp.c_str());
    why = std::system_category().message(int(error));
    return false;
  };
  std::size_t at = 0;
  while (at < bytes.size()) {
    const DWORD want = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - at, std::numeric_limits<DWORD>::max()));
    DWORD wrote = 0;
    if (!WriteFile(file, bytes.data() + at, want, &wrote, nullptr)) return fail(GetLastError());
    if (!wrote) return fail(ERROR_WRITE_FAULT);
    at += wrote;
  }
  if (!FlushFileBuffers(file)) return fail(GetLastError());
  if (!CloseHandle(file)) { file = INVALID_HANDLE_VALUE; return fail(GetLastError()); }
  file = INVALID_HANDLE_VALUE;
  if (!MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(GetLastError());
  return true;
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
