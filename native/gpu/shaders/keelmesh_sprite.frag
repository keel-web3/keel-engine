#version 450
// A sprite's pixels as they are (each texel one picture pixel); transparent texels are not drawn and leave the depth alone.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 2, binding = 0) uniform sampler2D sprite;
void main() {
  vec4 c = texture(sprite, vUv);
  if (c.a < 0.5) discard;
  outColor = vec4(c.rgb, 1.0);
}
