// A finite number as JavaScript writes it: Number::toString. In a header so that keel_codec and a module that writes keys share it.
#pragma once

#include <charconv>
#include <cmath>
#include <string>
#include <string_view>

namespace keel::js {

inline std::string number_text(double x) {
  if (x == 0) return "0";  // (and -0)
  std::string out;
  if (x < 0) {
    out += '-';
    x = -x;
  }
  // The shortest round-trip digits (to_chars picks the nearest when several are as short, as JavaScript does), then
  // Number::toString's layout: s the digits, k their count, n the decimal exponent (value = 0.s * 10^n).
  char buf[40];
  const auto r = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::scientific);
  const std::string_view sci(buf, static_cast<std::size_t>(r.ptr - buf));
  const std::size_t e = sci.find('e');
  std::string digits;
  for (char c : sci.substr(0, e))
    if (c != '.') digits += c;
  int exp10 = 0;
  {
    const std::string_view es = sci.substr(e + 1);
    const bool neg = es[0] == '-';
    for (char c : es.substr(1)) exp10 = exp10 * 10 + (c - '0');
    if (neg) exp10 = -exp10;
  }
  const int k = static_cast<int>(digits.size());
  const int n = exp10 + 1;
  if (k <= n && n <= 21) {
    out += digits;
    out.append(static_cast<std::size_t>(n - k), '0');
  } else if (0 < n && n <= 21) {
    out.append(digits, 0, static_cast<std::size_t>(n));
    out += '.';
    out.append(digits, static_cast<std::size_t>(n));
  } else if (-6 < n && n <= 0) {
    out += "0.";
    out.append(static_cast<std::size_t>(-n), '0');
    out += digits;
  } else {
    out += digits[0];
    if (k > 1) {
      out += '.';
      out.append(digits, 1);
    }
    out += 'e';
    out += n - 1 >= 0 ? '+' : '-';
    out += std::to_string(n - 1 >= 0 ? n - 1 : -(n - 1));
  }
  return out;
}

}  // namespace keel::js
