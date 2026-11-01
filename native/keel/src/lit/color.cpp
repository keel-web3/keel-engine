// Color, ported from packages/lit/src/math/Color.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include <limits>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <regex>

#include "keel/lit_math.hpp"

namespace keel::lit {
namespace {

Color _color;
HSL _hslA, _hslB;

double hue2rgb(double p, double q, double t) {
  if (t < 0.0) t += 1.0;
  if (t > 1.0) t -= 1.0;
  if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
  if (t < 1.0 / 2.0) return q;
  if (t < 2.0 / 3.0) return p + (q - p) * 6.0 * (2.0 / 3.0 - t);
  return p;
}

}  // namespace

const std::map<std::string, double, std::less<>>& Color::NAMES() {
  static const std::map<std::string, double, std::less<>> names{{"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aqua", 0x00FFFF}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF}, {"beige", 0xF5F5DC}, {"bisque", 0xFFE4C4}, {"black", 0x000000}, {"blanchedalmond", 0xFFEBCD}, {"blue", 0x0000FF}, {"blueviolet", 0x8A2BE2}, {"brown", 0xA52A2A}, {"burlywood", 0xDEB887}, {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00}, {"chocolate", 0xD2691E}, {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC}, {"crimson", 0xDC143C}, {"cyan", 0x00FFFF}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B}, {"darkgray", 0xA9A9A9}, {"darkgreen", 0x006400}, {"darkgrey", 0xA9A9A9}, {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B}, {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC}, {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F}, {"darkslateblue", 0x483D8B}, {"darkslategray", 0x2F4F4F}, {"darkslategrey", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3}, {"deeppink", 0xFF1493}, {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222}, {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22}, {"fuchsia", 0xFF00FF}, {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700}, {"goldenrod", 0xDAA520}, {"gray", 0x808080}, {"green", 0x008000}, {"greenyellow", 0xADFF2F}, {"grey", 0x808080}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4}, {"indianred", 0xCD5C5C}, {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA}, {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6}, {"lightcoral", 0xF08080}, {"lightcyan", 0xE0FFFF}, {"lightgoldenrodyellow", 0xFAFAD2}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightgrey", 0xD3D3D3}, {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA}, {"lightslategray", 0x778899}, {"lightslategrey", 0x778899}, {"lightsteelblue", 0xB0C4DE}, {"lightyellow", 0xFFFFE0}, {"lime", 0x00FF00}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6}, {"magenta", 0xFF00FF}, {"maroon", 0x800000}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3}, {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A}, {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970}, {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5}, {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"oldlace", 0xFDF5E6}, {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500}, {"orangered", 0xFF4500}, {"orchid", 0xDA70D6}, {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE}, {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5}, {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD}, {"powderblue", 0xB0E0E6}, {"purple", 0x800080}, {"rebeccapurple", 0x663399}, {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F}, {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072}, {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE}, {"sienna", 0xA0522D}, {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD}, {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xFFFAFA}, {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C}, {"teal", 0x008080}, {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE}, {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5}, {"yellow", 0xFFFF00}, {"yellowgreen", 0x9ACD32}};
  return names;
}

// const _colorKeywords: Readonly<Record<string, number>> = {
// const _cssColorSpace: Readonly<Record<string, string>> = { linear: "srgb-linear" };

Color& Color::setScalar(double scalar) {
  this->r = scalar;
  this->g = scalar;
  this->b = scalar;

  return *this;
}

Color& Color::setHex(double hex, ColorSpace colorSpace) {
  hex = std::floor(hex);
  const std::int32_t bits = to_int32(hex);

  this->r = ((bits >> 16) & 255) / 255.0;
  this->g = ((bits >> 8) & 255) / 255.0;
  this->b = (bits & 255) / 255.0;

  colorManagement.colorSpaceToWorking(*this, colorSpace);

  return *this;
}

Color& Color::setRGB(double r, double g, double b, ColorSpace colorSpace) {
  this->r = r;
  this->g = g;
  this->b = b;

  colorManagement.colorSpaceToWorking(*this, colorSpace);

  return *this;
}

Color& Color::setHSL(double h, double s, double l, ColorSpace colorSpace) {
  // (h, s and l in [0, 1])
  h = lit::euclideanModulo(h, 1.0);
  s = lit::clamp(s, 0.0, 1.0);
  l = lit::clamp(l, 0.0, 1.0);

  if (s == 0.0) {
    this->r = this->g = this->b = l;
  } else {
    const double p = l <= 0.5 ? l * (1.0 + s) : l + s - (l * s);
    const double q = (2.0 * l) - p;

    this->r = hue2rgb(q, p, h + 1.0 / 3.0);
    this->g = hue2rgb(q, p, h);
    this->b = hue2rgb(q, p, h - 1.0 / 3.0);
  }

  colorManagement.colorSpaceToWorking(*this, colorSpace);

  return *this;
}

Color& Color::setStyle(std::string_view styleText, ColorSpace colorSpace) {
  const std::string style(styleText);
  const auto parseFloat = [](const std::string& text) { return std::strtod(text.c_str(), nullptr); };
  const auto handleAlpha = [](const std::ssub_match&) {};  // (r180 warns that alpha is ignored)

  std::smatch m;

  static const std::regex functional(R"(^(\w+)\(([^\)]*)\))"), hexed(R"(^\#([A-Fa-f\d]+)$)");
  static const std::regex rgb(R"(^\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*(?:,\s*(\d*\.?\d+)\s*)?$)");
  static const std::regex rgbPercent(R"(^\s*(\d+)\%\s*,\s*(\d+)\%\s*,\s*(\d+)\%\s*(?:,\s*(\d*\.?\d+)\s*)?$)");
  static const std::regex hsl(R"(^\s*(\d*\.?\d+)\s*,\s*(\d*\.?\d+)\%\s*,\s*(\d*\.?\d+)\%\s*(?:,\s*(\d*\.?\d+)\s*)?$)");

  if (std::regex_search(style, m, functional)) {
    // (rgb / hsl)
    std::smatch color;
    const std::string name = m[1].str();
    const std::string components = m[2].str();

    if (name == "rgb" || name == "rgba") {
      if (std::regex_search(components, color, rgb)) {
        handleAlpha(color[4]);
        return this->setRGB(js::min(255, parseFloat(color[1].str())) / 255, js::min(255, parseFloat(color[2].str())) / 255, js::min(255, parseFloat(color[3].str())) / 255, colorSpace);
      }
      if (std::regex_search(components, color, rgbPercent)) {
        handleAlpha(color[4]);
        return this->setRGB(js::min(100, parseFloat(color[1].str())) / 100, js::min(100, parseFloat(color[2].str())) / 100, js::min(100, parseFloat(color[3].str())) / 100, colorSpace);
      }
    } else if (name == "hsl" || name == "hsla") {
      if (std::regex_search(components, color, hsl)) {
        handleAlpha(color[4]);
        return this->setHSL(parseFloat(color[1].str()) / 360, parseFloat(color[2].str()) / 100, parseFloat(color[3].str()) / 100, colorSpace);
      }
    }
  } else if (std::regex_search(style, m, hexed)) {
    // (hex)
    const std::string hex = m[1].str();
    const std::size_t size = hex.size();
    const auto digit = [&](std::size_t i) { return static_cast<double>(std::strtol(hex.substr(i, 1).c_str(), nullptr, 16)); };

    if (size == 3) {
      // (#ff0)
      return this->setRGB(digit(0) / 15, digit(1) / 15, digit(2) / 15, colorSpace);
    }
    if (size == 6) {
      // (#ff0000)
      return this->setHex(static_cast<double>(std::strtol(hex.c_str(), nullptr, 16)), colorSpace);
    }
  } else if (!style.empty()) {
    return this->setColorName(style, colorSpace);
  }

  return *this;
}

Color& Color::setColorName(std::string_view style, ColorSpace colorSpace) {
  // (an X11 colour name; the full list is Color::NAMES)
  std::string lower(style);
  for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const auto hex = NAMES().find(lower);
  if (hex != NAMES().end()) this->setHex(hex->second, colorSpace);
  return *this;
}

Color Color::clone() const {
  Color c;
  c.r = this->r;
  c.g = this->g;
  c.b = this->b;
  return c;
}

Color& Color::copy(const Color& color) {
  this->r = color.r;
  this->g = color.g;
  this->b = color.b;

  return *this;
}

Color& Color::copySRGBToLinear(const Color& color) {
  this->r = srgbToLinear(color.r);
  this->g = srgbToLinear(color.g);
  this->b = srgbToLinear(color.b);

  return *this;
}

Color& Color::copyLinearToSRGB(const Color& color) {
  this->r = linearToSrgb(color.r);
  this->g = linearToSrgb(color.g);
  this->b = linearToSrgb(color.b);

  return *this;
}

Color& Color::convertSRGBToLinear() {
  this->copySRGBToLinear(*this);

  return *this;
}

Color& Color::convertLinearToSRGB() {
  this->copyLinearToSRGB(*this);

  return *this;
}

double Color::getHex(ColorSpace colorSpace) const {
  colorManagement.workingToColorSpace(_color.copy(*this), colorSpace);

  return jsmath::round(lit::clamp(_color.r * 255.0, 0.0, 255.0)) * 65536.0 + jsmath::round(lit::clamp(_color.g * 255.0, 0.0, 255.0)) * 256.0 + jsmath::round(lit::clamp(_color.b * 255.0, 0.0, 255.0));
}

std::string Color::getHexString(ColorSpace colorSpace) const {
  char text[32];
  std::snprintf(text, sizeof text, "%06llx", static_cast<unsigned long long>(this->getHex(colorSpace)));
  const std::string full = text;
  return full.substr(full.size() - 6);
}

HSL& Color::getHSL(HSL& target, ColorSpace colorSpace) const {
  // (h, s and l in [0, 1])
  colorManagement.workingToColorSpace(_color.copy(*this), colorSpace);

  auto r = _color.r, g = _color.g, b = _color.b;

  const double max = js::max(r, g, b);
  const double min = js::min(r, g, b);

  // (hue stays undefined, as in r180, when max matches no channel: NaN in)
  double hue = std::numeric_limits<double>::quiet_NaN(), saturation;
  const double lightness = (min + max) / 2.0;

  if (min == max) {
    hue = 0.0;
    saturation = 0.0;
  } else {
    const double delta = max - min;

    saturation = lightness <= 0.5 ? delta / (max + min) : delta / (2.0 - max - min);

    if (max == r) hue = (g - b) / delta + (g < b ? 6.0 : 0.0);
    else if (max == g) hue = (b - r) / delta + 2.0;
    else if (max == b) hue = (r - g) / delta + 4.0;

    hue /= 6.0;
  }

  target.h = hue;
  target.s = saturation;
  target.l = lightness;

  return target;
}

RGB& Color::getRGB(RGB& target, ColorSpace colorSpace) const {
  colorManagement.workingToColorSpace(_color.copy(*this), colorSpace);

  target.r = _color.r;
  target.g = _color.g;
  target.b = _color.b;

  return target;
}

std::string Color::getStyle(ColorSpace colorSpace) const {
  colorManagement.workingToColorSpace(_color.copy(*this), colorSpace);

  auto r = _color.r, g = _color.g, b = _color.b;

  if (colorSpace != ColorSpace::srgb) {
    // (CSS Color Module Level 4: https://www.w3.org/TR/css-color-4/#predefined)
    return "color(" + std::string(colorSpace == ColorSpace::linear ? "srgb-linear" : name_of(colorSpace)) + " " + js_fixed3(r) + " " + js_fixed3(g) + " " + js_fixed3(b) + ")";
  }

  return "rgb(" + js_int_text(jsmath::round(r * 255.0)) + "," + js_int_text(jsmath::round(g * 255.0)) + "," + js_int_text(jsmath::round(b * 255.0)) + ")";
}

Color& Color::offsetHSL(double h, double s, double l) {
  this->getHSL(_hslA);

  return this->setHSL(_hslA.h + h, _hslA.s + s, _hslA.l + l);
}

Color& Color::add(const Color& color) {
  this->r += color.r;
  this->g += color.g;
  this->b += color.b;

  return *this;
}

Color& Color::addColors(const Color& color1, const Color& color2) {
  this->r = color1.r + color2.r;
  this->g = color1.g + color2.g;
  this->b = color1.b + color2.b;

  return *this;
}

Color& Color::addScalar(double s) {
  this->r += s;
  this->g += s;
  this->b += s;

  return *this;
}

Color& Color::sub(const Color& color) {
  this->r = js::max(0.0, this->r - color.r);
  this->g = js::max(0.0, this->g - color.g);
  this->b = js::max(0.0, this->b - color.b);

  return *this;
}

Color& Color::multiply(const Color& color) {
  this->r *= color.r;
  this->g *= color.g;
  this->b *= color.b;

  return *this;
}

Color& Color::multiplyScalar(double s) {
  this->r *= s;
  this->g *= s;
  this->b *= s;

  return *this;
}

Color& Color::lerp(const Color& color, double alpha) {
  this->r += (color.r - this->r) * alpha;
  this->g += (color.g - this->g) * alpha;
  this->b += (color.b - this->b) * alpha;

  return *this;
}

Color& Color::lerpColors(const Color& color1, const Color& color2, double alpha) {
  this->r = color1.r + (color2.r - color1.r) * alpha;
  this->g = color1.g + (color2.g - color1.g) * alpha;
  this->b = color1.b + (color2.b - color1.b) * alpha;

  return *this;
}

Color& Color::lerpHSL(const Color& color, double alpha) {
  this->getHSL(_hslA);
  color.getHSL(_hslB);

  const double h = lit::lerp(_hslA.h, _hslB.h, alpha);
  const double s = lit::lerp(_hslA.s, _hslB.s, alpha);
  const double l = lit::lerp(_hslA.l, _hslB.l, alpha);

  this->setHSL(h, s, l);

  return *this;
}

Color& Color::setFromVector3(const Vector3& v) {
  this->r = v.x;
  this->g = v.y;
  this->b = v.z;

  return *this;
}

Color& Color::applyMatrix3(const Matrix3& m) {
  const double r = this->r, g = this->g, b = this->b;
  auto& e = m.elements;

  this->r = e[0] * r + e[3] * g + e[6] * b;
  this->g = e[1] * r + e[4] * g + e[7] * b;
  this->b = e[2] * r + e[5] * g + e[8] * b;

  return *this;
}

bool Color::equals(const Color& c) const {
  return (c.r == this->r) && (c.g == this->g) && (c.b == this->b);
}

Color& Color::fromArray(std::span<const double> array, int offset) {
  this->r = array[offset];
  this->g = array[offset + 1];
  this->b = array[offset + 2];

  return *this;
}

}  // namespace keel::lit
