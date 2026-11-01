// What a WebAssembly part offers its glue: one flat C interface, plain numbers and pointers, and one result buffer.
// KP_EXPORT names a function the glue calls. KP_GUARD turns a C++ throw into an error the glue rethrows, so a refusal in C++ stays a refusal.
#pragma once

#include <emscripten/em_macros.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#define KP_EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

namespace kp {

/** The bytes of the last result. The glue copies them out before the next call. */
void out(const void* data, std::size_t bytes);
template <class T>
void out(std::span<const T> items) { out(items.data(), items.size_bytes()); }
template <class T>
void out(const std::vector<T>& items) { out(items.data(), items.size() * sizeof(T)); }
inline void out(std::string_view text) { out(text.data(), text.size()); }

void fail(const char* why);
inline std::string_view text(const char* at, std::size_t bytes) { return {at, bytes}; }

}  // namespace kp

/** 1 when the body ran, 0 when it threw: kp_error_ptr and kp_error_len then hold why. */
#define KP_GUARD(...)                          \
  try {                                        \
    __VA_ARGS__;                               \
    return 1;                                  \
  } catch (const std::exception& e) {          \
    kp::fail(e.what());                        \
    return 0;                                  \
  } catch (...) {                              \
    kp::fail("unknown");                       \
    return 0;                                  \
  }
