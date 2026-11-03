// Node-API wrapper over shared/native/present_mac.mm. Mac only: Windows parents the viewport's window directly.
#include <node_api.h>
#include <vector>
#include "../../shared/native/present.h"

#define ARGS(n) size_t argc = n; napi_value argv[n]; napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr)

static double num(napi_env env, napi_value v) { double d = 0; napi_get_value_double(env, v, &d); return d; }

static napi_value start(napi_env env, napi_callback_info info) {
  ARGS(2);
  void* data; size_t len;
  napi_get_buffer_info(env, argv[0], &data, &len); // getNativeWindowHandle(): an NSView*
  e0_present_start(*(void**)data, (int)num(env, argv[1]));
  return nullptr;
}
static napi_value bind(napi_env env, napi_callback_info info) {
  ARGS(3);
  uint32_t n = 0; napi_get_array_length(env, argv[0], &n);
  std::vector<unsigned> ids(n);
  for (uint32_t i = 0; i < n; i++) { napi_value v; napi_get_element(env, argv[0], i, &v); ids[i] = (unsigned)num(env, v); }
  e0_present_bind(ids.data(), (int)n, (int)num(env, argv[1]), (int)num(env, argv[2]));
  return nullptr;
}
static napi_value rect(napi_env env, napi_callback_info info) {
  ARGS(4);
  e0_present_rect(num(env, argv[0]), num(env, argv[1]), num(env, argv[2]), num(env, argv[3]));
  return nullptr;
}
static napi_value visible(napi_env env, napi_callback_info info) {
  ARGS(1);
  e0_present_visible((int)num(env, argv[0]));
  return nullptr;
}
static napi_value host(napi_env env, napi_callback_info info) {
  ARGS(1);
  void* data; size_t len;
  napi_get_buffer_info(env, argv[0], &data, &len);
  e0_present_host(*(void**)data);
  return nullptr;
}
static napi_value cursor(napi_env env, napi_callback_info info) {
  ARGS(3);
  char path[1024]; size_t len;
  napi_get_value_string_utf8(env, argv[0], path, sizeof path, &len);
  e0_present_cursor(path, num(env, argv[1]), num(env, argv[2]));
  return nullptr;
}
static napi_value drain(napi_env env, napi_callback_info) {
  std::vector<float> out(20000);
  int n = e0_present_drain(out.data(), (int)out.size());
  napi_value arr; napi_create_array_with_length(env, n, &arr);
  for (int i = 0; i < n; i++) { napi_value v; napi_create_double(env, out[i], &v); napi_set_element(env, arr, i, v); }
  return arr;
}

NAPI_MODULE_INIT() {
  napi_property_descriptor props[] = {
    {"start", 0, start, 0, 0, 0, napi_default, 0}, {"bind", 0, bind, 0, 0, 0, napi_default, 0},
    {"rect", 0, rect, 0, 0, 0, napi_default, 0}, {"visible", 0, visible, 0, 0, 0, napi_default, 0},
    {"drain", 0, drain, 0, 0, 0, napi_default, 0}, {"host", 0, host, 0, 0, 0, napi_default, 0},
    {"cursor", 0, cursor, 0, 0, 0, napi_default, 0},
  };
  napi_define_properties(env, exports, 7, props);
  return exports;
}
