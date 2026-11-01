#include "kp.hpp"

#include <cstdlib>
#include <cstring>

namespace {
std::vector<unsigned char> result;
std::string error;
}  // namespace

namespace kp {
void out(const void* data, std::size_t bytes) {
  result.resize(bytes);
  if (bytes) std::memcpy(result.data(), data, bytes);
}
void fail(const char* why) { error = why; }
}  // namespace kp

KP_EXPORT void* kp_alloc(std::size_t bytes) { return std::malloc(bytes ? bytes : 1); }
KP_EXPORT void kp_free(void* at) { std::free(at); }
/** Nothing at all: what crossing the boundary costs on its own. */
KP_EXPORT double kp_nop(double x) { return x; }
KP_EXPORT const void* kp_out_ptr() { return result.data(); }
KP_EXPORT std::size_t kp_out_len() { return result.size(); }
KP_EXPORT const char* kp_error_ptr() { return error.data(); }
KP_EXPORT std::size_t kp_error_len() { return error.size(); }
