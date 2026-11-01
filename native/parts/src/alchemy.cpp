// keel/alchemy: evalExpr. The glue flattens a checked expression to pairs of (op, value), children first, and this runs them.
#include <cmath>
#include <vector>

#include "keel/js_math.hpp"
#include "kp.hpp"

namespace {

namespace js = keel::js;
constexpr double LIMIT = 1e6;
constexpr int CODE_DOUBLES = 8192;
enum Op { PUSH, ADD, SUB, MUL, DIV, MIN, MAX, CLAMP, NEG, ABS, FLOOR, STEP };

alignas(8) double code_in[CODE_DOUBLES];
double stack[CODE_DOUBLES];
std::vector<double> held;

double run(const double* code, int pairs) {
  int top = 0;
  for (int i = 0; i < pairs; i += 1) {
    const int op = static_cast<int>(code[i * 2]);
    const double arg = code[i * 2 + 1];
    if (op == PUSH) { stack[top++] = arg; continue; }
    const int argc = static_cast<int>(arg);
    const double* a = stack + top - argc;
    double v = 0;
    switch (op) {
      case ADD: v = 0; for (int k = 0; k < argc; k += 1) v += a[k]; break;
      case SUB: v = a[0] - a[1]; break;
      case MUL: v = 1; for (int k = 0; k < argc; k += 1) v *= a[k]; break;
      case DIV: v = a[1] == 0 ? 0 : a[0] / a[1]; break;
      case MIN: v = a[0]; for (int k = 1; k < argc; k += 1) v = js::min(v, a[k]); break;
      case MAX: v = a[0]; for (int k = 1; k < argc; k += 1) v = js::max(v, a[k]); break;
      case CLAMP: v = a[0] < a[1] ? a[1] : a[0] > a[2] ? a[2] : a[0]; break;
      case NEG: v = -a[0]; break;
      case ABS: v = std::fabs(a[0]); break;
      case FLOOR: v = std::floor(a[0]); break;
      case STEP: v = a[0] >= a[1] ? 1 : 0; break;
      default: v = 0;
    }
    top -= argc;
    stack[top++] = std::isfinite(v) ? (v > LIMIT ? LIMIT : v < -LIMIT ? -LIMIT : v) : 0;
  }
  return stack[0];
}

}  // namespace

KP_EXPORT double* kp_expr_code() { return code_in; }
KP_EXPORT int kp_expr_capacity() { return CODE_DOUBLES; }
KP_EXPORT double kp_expr_run(int pairs) { return run(code_in, pairs); }
KP_EXPORT void kp_expr_prepare(int pairs) { held.assign(code_in, code_in + pairs * 2); }
/** The first number moves a hair each turn, or the compiler could lift the run out of the loop. */
KP_EXPORT double kp_expr_repeat(int n) {
  const double base = held[1];
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held[1] = base + i * 1e-9;
    sum += run(held.data(), static_cast<int>(held.size() / 2));
  }
  held[1] = base;
  return sum;
}
