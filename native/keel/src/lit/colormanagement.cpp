// colorManagement, ported from packages/lit/src/math/ColorManagement.ts: r180 (MIT, see packages/lit/NOTICE).
#include <stdexcept>
#include "keel/lit_math.hpp"

namespace keel::lit {
namespace {

const Matrix3 LINEAR_REC709_TO_XYZ = Matrix3().set(0.4123908, 0.3575843, 0.1804808, 0.2126390, 0.7151687, 0.0721923, 0.0193308, 0.1191948, 0.9505322);
const Matrix3 XYZ_TO_LINEAR_REC709 = Matrix3().set(3.2409699, -1.5373832, -0.4986108, -0.9692436, 1.8759675, 0.0415551, 0.0556301, -0.2039770, 1.0569715);
constexpr std::array<double, 6> REC709_PRIMARIES{0.640, 0.330, 0.300, 0.600, 0.150, 0.060};
constexpr std::array<double, 3> REC709_LUMINANCE_COEFFICIENTS{0.2126, 0.7152, 0.0722};
constexpr std::array<double, 2> D65{0.3127, 0.3290};

const ColorSpaceDefinition kLinear{&REC709_PRIMARIES, D65, ColorTransfer::linear, LINEAR_REC709_TO_XYZ, XYZ_TO_LINEAR_REC709, REC709_LUMINANCE_COEFFICIENTS, ColorSpace::srgb, ColorSpace::srgb};
const ColorSpaceDefinition kSrgb{&REC709_PRIMARIES, D65, ColorTransfer::srgb, LINEAR_REC709_TO_XYZ, XYZ_TO_LINEAR_REC709, REC709_LUMINANCE_COEFFICIENTS, std::nullopt, ColorSpace::srgb};

}  // namespace

ColorManagement colorManagement;
ColorSpace working_color_space() { return colorManagement.workingColorSpace; }

double srgbToLinear(double c) { return (c < 0.04045) ? c * 0.0773993808 : jsmath::pow(c * 0.9478672986 + 0.0521327014, 2.4); }
double linearToSrgb(double c) { return (c < 0.0031308) ? c * 12.92 : 1.055 * (jsmath::pow(c, 0.41666)) - 0.055; }

const ColorSpaceDefinition& ColorManagement::space(ColorSpace colorSpace) const {
  if (colorSpace == ColorSpace::linear) return kLinear;
  if (colorSpace == ColorSpace::srgb) return kSrgb;
  throw std::runtime_error("keel/lit colorManagement: no colour space");
}

Color& ColorManagement::convert(Color& color, ColorSpace sourceColorSpace, ColorSpace targetColorSpace) const {
  if (enabled == false || sourceColorSpace == targetColorSpace || sourceColorSpace == ColorSpace::none || targetColorSpace == ColorSpace::none) return color;

  const ColorSpaceDefinition& source = space(sourceColorSpace);
  const ColorSpaceDefinition& target = space(targetColorSpace);

  if (source.transfer == ColorTransfer::srgb) {
    color.r = srgbToLinear(color.r);
    color.g = srgbToLinear(color.g);
    color.b = srgbToLinear(color.b);
  }

  if (source.primaries != target.primaries) {
    color.applyMatrix3(source.toXYZ);
    color.applyMatrix3(target.fromXYZ);
  }

  if (target.transfer == ColorTransfer::srgb) {
    color.r = linearToSrgb(color.r);
    color.g = linearToSrgb(color.g);
    color.b = linearToSrgb(color.b);
  }

  return color;
}

Color& ColorManagement::workingToColorSpace(Color& color, ColorSpace targetColorSpace) const { return convert(color, workingColorSpace, targetColorSpace); }
Color& ColorManagement::colorSpaceToWorking(Color& color, ColorSpace sourceColorSpace) const { return convert(color, sourceColorSpace, workingColorSpace); }
const std::array<double, 6>& ColorManagement::getPrimaries(ColorSpace colorSpace) const { return *space(colorSpace).primaries; }
ColorTransfer ColorManagement::getTransfer(ColorSpace colorSpace) const {
  if (colorSpace == ColorSpace::none) return ColorTransfer::linear;
  return space(colorSpace).transfer;
}
std::string_view ColorManagement::getToneMappingMode(ColorSpace colorSpace) const {
  space(colorSpace);
  return "standard";
}
Vector3& ColorManagement::getLuminanceCoefficients(Vector3& target, std::optional<ColorSpace> colorSpace) const {
  return target.fromArray(space(colorSpace.value_or(workingColorSpace)).luminanceCoefficients);
}
Matrix3& ColorManagement::_getMatrix(Matrix3& targetMatrix, ColorSpace sourceColorSpace, ColorSpace targetColorSpace) const {
  return targetMatrix.copy(space(sourceColorSpace).toXYZ).multiply(space(targetColorSpace).fromXYZ);
}
ColorSpace ColorManagement::_getDrawingBufferColorSpace(ColorSpace colorSpace) const { return *space(colorSpace).drawingBufferColorSpace; }
ColorSpace ColorManagement::_getUnpackColorSpace(std::optional<ColorSpace> colorSpace) const { return *space(colorSpace.value_or(workingColorSpace)).unpackColorSpace; }

}  // namespace keel::lit
