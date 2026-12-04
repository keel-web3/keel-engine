// packages/flora/src: the shaders of motion.ts, field.ts, plant-field.ts and shells.ts verbatim, injected into a LitMaterial.
#pragma once

namespace keel::flora {

inline constexpr const char* kFloraMotionHead =
    R"GLSL(
uniform vec4 uFloraFrame;
uniform sampler2D uFloraMotion;
vec3 floraField(vec2 at) {
  vec4 t = texture2D(uFloraMotion, (at - uFloraFrame.xy) * uFloraFrame.zw);
  return vec3((t.rg * 255.0 - 128.0) / 127.0, t.b);
}
float floraGustAt(float along, float time) {
  float g = 0.5 + 0.5 * sin(time * 1.3 - along * 0.35) * sin(time * 0.47 - along * 0.13 + 1.7);
  return g * g;
}
)GLSL";

inline constexpr const char* kFloraVertexHead =
    R"GLSL(
attribute vec3 aCard;
attribute vec4 aFlora;
attribute vec3 aFloraTint;
attribute vec3 aFloraBloom;
attribute vec3 aFloraGround;
uniform vec4 uFloraWind;
uniform vec4 uFloraPush[4];
uniform vec4 uFloraMode;
uniform vec4 uFloraLod;
uniform vec3 uFloraThin;
varying vec3 vCard;
varying float vFloraCell;
varying vec3 vFloraTint;
varying vec3 vFloraBloom;
varying float vFloraDistance;
varying float vFloraBlade;
#ifdef FLORA_MOTION

uniform vec4 uFloraFrame;
uniform sampler2D uFloraMotion;
vec3 floraField(vec2 at) {
  vec4 t = texture2D(uFloraMotion, (at - uFloraFrame.xy) * uFloraFrame.zw);
  return vec3((t.rg * 255.0 - 128.0) / 127.0, t.b);
}
float floraGustAt(float along, float time) {
  float g = 0.5 + 0.5 * sin(time * 1.3 - along * 0.35) * sin(time * 0.47 - along * 0.13 + 1.7);
  return g * g;
}

#endif
)GLSL";

inline constexpr const char* kFloraVertexNormal =
    R"GLSL(
  mat3 floraBasis = mat3(instanceMatrix);
  mat3 floraInverse = inverse(floraBasis);
  vec3 floraOrigin = instanceMatrix[3].xyz;
  float floraHeight = length(floraBasis[1]);
  vec2 floraDir = uFloraWind.yz;
  float floraAlong = dot(floraOrigin.xz, floraDir);
  float floraT = uFloraWind.w;
  float floraGust = 0.5 + 0.5 * sin(floraT * 1.3 - floraAlong * 0.35) * sin(floraT * 0.47 - floraAlong * 0.13 + 1.7);
  floraGust *= floraGust;
  float floraSeen = distance(cameraPosition, (modelMatrix * vec4(floraOrigin, 1.0)).xyz);
  float floraFar = uFloraThin.y > uFloraThin.x ? smoothstep(uFloraThin.x, uFloraThin.y, floraSeen) : 0.0;
  // Far grass barely stirs: at that size wind only shimmers.
  float floraFree = aCard.z * uFloraMode.w * (1.0 - floraFar * 0.8);
  float floraSize = clamp((mix(1.0, uFloraThin.z, floraFar) - aFlora.y) / 0.1 + 1.0, 0.0, 1.0);
  if (uFloraLod.z > 0.5 && uFloraLod.z < 1.5 && (aFlora.z < 0.5 || floraSeen > uFloraLod.x + uFloraLod.y)) floraSize = 0.0;
  if (uFloraLod.z > 1.5 && aFlora.z > 0.5 && floraSeen < uFloraLod.x - uFloraLod.y) floraSize = 0.0;
  float floraLean = uFloraWind.x * (0.3 + 0.9 * floraGust);
  float floraFlick = (0.035 + uFloraWind.x * 0.1) * sin(floraT * (2.6 + aFlora.y) + aFlora.y * 6.2832 + floraAlong * 0.8);
  vec3 floraBend = vec3(floraDir.x, 0.0, floraDir.y) * (floraLean + floraFlick);
  floraBend.xz += vec2(-floraDir.y, floraDir.x) * floraFlick * 0.4;
  for (int i = 0; i < 4; i++) {
    vec4 push = uFloraPush[i];
    if (push.w <= 0.0) continue;
    vec2 away = floraOrigin.xz - push.xy;
    float d = length(away);
    float k = push.w * (1.0 - smoothstep(push.z * 0.35, push.z, d));
    if (k <= 0.0) continue;
    floraBend.xz += away / max(d, 1e-3) * k * 0.9;
    floraBend.y -= k * 0.45;
  }
#ifdef FLORA_MOTION
  vec3 floraMoved = floraField(floraOrigin.xz);
  floraBend.xz += floraMoved.xy * 1.1;
  floraBend.y -= floraMoved.z * 0.55;
#endif
  vec3 floraShift = floraInverse * (floraBend * floraFree * floraHeight);
  vec3 objectNormal = uFloraMode.x < 0.5 ? normal : uFloraMode.x < 1.5 ? floraInverse * aFloraGround : normalize(vec3(position.x, 0.35 + position.y * 0.4, position.z));
  vCard = aCard;
  vFloraCell = aFlora.x;
  vFloraBlade = aFlora.z;
  vFloraTint = aFloraTint;
  vFloraBloom = aFloraBloom;
#ifdef USE_TANGENT
  vec3 objectTangent = vec3(tangent.xyz);
#endif)GLSL";

inline constexpr const char* kFloraVertexBegin =
    R"GLSL(
  vec3 transformed = vec3(position);
#ifdef FLORA_FACE
  vec3 floraEye = floraInverse * ((inverse(modelMatrix) * vec4(cameraPosition, 1.0)).xyz - floraOrigin);
  float floraYaw = atan(floraEye.x, floraEye.z);
  transformed.xz = vec2(transformed.x * cos(floraYaw), -transformed.x * sin(floraYaw));
#endif
  transformed.y *= uFloraMode.y;
  transformed += floraShift;
  transformed *= floraSize;
  vFloraDistance = floraSeen;)GLSL";

inline constexpr const char* kFloraFragmentHead =
    R"GLSL(
uniform sampler2D uFloraAtlas;
uniform vec4 uFloraCell;
uniform vec4 uFloraLod;
uniform vec3 uFloraAccent;
uniform vec2 uFloraRoot;
varying vec3 vCard;
varying float vFloraCell;
varying vec3 vFloraTint;
varying vec3 vFloraBloom;
varying float vFloraDistance;
varying float vFloraBlade;
float floraBayer(vec2 p) {
  vec2 q = mod(floor(p), 4.0);
  float m = mod(q.x + q.y * 4.0, 16.0);
  return fract(m * 0.4375 + floor(m * 0.25) * 0.3125);
}
)GLSL";

inline constexpr const char* kFloraFragmentMap =
    R"GLSL(
  if (uFloraLod.z > 0.5 && vFloraBlade > 0.5) {
    float floraNear = smoothstep(uFloraLod.x + uFloraLod.y, uFloraLod.x - uFloraLod.y, vFloraDistance);
    float floraKeep = uFloraLod.z < 1.5 ? floraNear : 1.0 - floraNear;
    if (floraKeep < floraBayer(gl_FragCoord.xy)) discard;
  }
#ifdef FLORA_SPRITE
  vec2 floraAt = vec2(mod(vFloraCell, uFloraCell.z), floor(vFloraCell / uFloraCell.z));
  vec4 floraTexel = texture2D(uFloraAtlas, (floraAt + clamp(vCard.xy, 0.001, 0.999)) * uFloraCell.xy);
  if (floraTexel.a < 0.5) discard;
  float floraShade = floraTexel.r;
  int floraRole = int(floraTexel.g * 3.0 + 0.5);
#else
  float floraShade = clamp(0.2 + vCard.y * 0.85 - abs(vCard.x - 0.5) * 0.3, 0.0, 1.0);
  int floraRole = 0;
#endif
  vec3 floraColor = floraRole == 2 ? vFloraBloom : floraRole == 3 ? uFloraAccent : vFloraTint;
  float floraStep = floraShade < 0.17 ? 0.58 : floraShade < 0.5 ? 0.78 : floraShade < 0.83 ? 0.93 : 1.1;
  if (floraRole == 1) floraStep *= 0.82;
  floraColor *= floraStep * mix(1.0 - uFloraRoot.x, 1.0, smoothstep(0.0, uFloraRoot.y, vCard.y));
  diffuseColor.rgb = floraColor;)GLSL";

inline constexpr const char* kFloraNormal =
    R"GLSL(#include <normal_fragment_begin>
#ifdef FLORA_KEEP_NORMAL
#ifdef DOUBLE_SIDED
  normal *= faceDirection;
#endif
#endif)GLSL";

inline constexpr const char* kPlantVertexHead =
    R"GLSL(
attribute vec4 aPart;
attribute vec2 aShade;
attribute vec3 aOwn;
#ifndef PLANT_WORLD
attribute vec3 aPlantTint;
attribute vec3 aPlantBloom;
attribute vec2 aPlantLife;
attribute vec4 aPlantBand;
#else
uniform vec3 uPlantTint;
uniform vec3 uPlantBloom;
uniform float uPlantFar;
#endif
uniform vec4 uFloraWind;
uniform vec2 uPlantGrow;
varying vec3 vPlantColor;
varying float vPlantAlong;
varying vec2 vPlantKeep;

uniform vec4 uFloraFrame;
uniform sampler2D uFloraMotion;
vec3 floraField(vec2 at) {
  vec4 t = texture2D(uFloraMotion, (at - uFloraFrame.xy) * uFloraFrame.zw);
  return vec3((t.rg * 255.0 - 128.0) / 127.0, t.b);
}
float floraGustAt(float along, float time) {
  float g = 0.5 + 0.5 * sin(time * 1.3 - along * 0.35) * sin(time * 0.47 - along * 0.13 + 1.7);
  return g * g;
}

)GLSL";

inline constexpr const char* kPlantVertexBegin =
    R"GLSL(
  vec3 transformed = vec3(position);
#ifdef PLANT_WORLD
  vec3 plantRoot = position;
  float plantTall = 1.0, plantFree = 1.0, plantBeat = 0.37;
  mat3 plantBack = mat3(1.0);
  vec3 plantTint = uPlantTint, plantBloom = uPlantBloom;
#else
  mat3 plantBasis = mat3(instanceMatrix);
  mat3 plantBack = inverse(plantBasis);
  vec3 plantRoot = instanceMatrix[3].xyz;
  float plantTall = length(plantBasis[1]), plantFree = aPlantLife.y, plantBeat = aPlantLife.x;
  vec3 plantTint = aPlantTint, plantBloom = aPlantBloom;
  transformed *= uPlantGrow.x;
  float plantSeen = distance(cameraPosition, (modelMatrix * vec4(plantRoot, 1.0)).xyz);
  float plantGone = smoothstep(aPlantBand.y - aPlantBand.z, aPlantBand.y + aPlantBand.z, plantSeen);
  float plantIn = smoothstep(aPlantBand.x - aPlantBand.z, aPlantBand.x + aPlantBand.z, plantSeen);
  // The last level shrinks to its root instead of dotting away.
  if (aPlantBand.w > 1.5) { transformed *= 1.0 - plantGone; plantGone = 0.0; }
  vPlantKeep = vec2(plantIn * (1.0 - plantGone), mod(aPlantBand.w, 2.0));
#endif
#ifdef PLANT_WORLD
  // Stems this fine only shimmer from afar, so they go first.
  vPlantKeep = vec2(1.0 - smoothstep(uPlantFar * 0.7, uPlantFar, distance(cameraPosition, (modelMatrix * vec4(transformed, 1.0)).xyz)), 0.0);
#endif
  vec2 plantDir = uFloraWind.yz;
  float plantT = uFloraWind.w, plantAlongWind = dot(plantRoot.xz, plantDir);
  float plantGust = floraGustAt(plantAlongWind, plantT);
  vec3 plantMoved = floraField(plantRoot.xz);
  float plantLean = uFloraWind.x * (0.22 + 0.95 * plantGust) * plantFree;
  float plantRock = (0.012 + 0.07 * uFloraWind.x * (0.4 + plantGust)) * sin(plantT * (1.7 + plantBeat) + (aPart.z + plantBeat) * 6.2832 + plantAlongWind * 0.5);
  float plantLeaf = aPart.w * (0.006 + 0.03 * uFloraWind.x) * sin(plantT * (6.0 + aPart.z * 5.0) + aPart.z * 40.0 + position.y * 11.0);
  vec3 plantBend = vec3(plantDir.x, 0.0, plantDir.y) * (plantLean + plantRock * plantFree) + vec3(plantMoved.x, 0.0, plantMoved.y) * 1.05 * plantFree;
  plantBend.y -= (plantMoved.z * 0.55 * plantFree + plantLean * plantLean * 0.3);
  plantBend *= aPart.y * plantTall;
  plantBend += normal * plantLeaf;
  transformed += plantBack * plantBend;
  float plantRole = aPart.x;
  vPlantColor = (plantRole < 0.5 ? plantTint : plantRole < 1.5 ? aOwn : plantBloom) * aShade.x;
  vPlantAlong = aShade.y;)GLSL";

inline constexpr const char* kPlantFragmentHead =
    R"GLSL(
uniform vec2 uPlantGrow;
varying vec3 vPlantColor;
varying float vPlantAlong;
varying vec2 vPlantKeep;
float plantBayer(vec2 p) {
  vec2 q = mod(floor(p), 4.0);
  float m = mod(q.x + q.y * 4.0, 16.0);
  return fract(m * 0.4375 + floor(m * 0.25) * 0.3125);
}
)GLSL";

inline constexpr const char* kPlantFragmentMap =
    R"GLSL(
  if (vPlantAlong > uPlantGrow.y) discard;
  float plantDither = plantBayer(gl_FragCoord.xy);
  if (vPlantKeep.x < (vPlantKeep.y > 0.5 ? 1.0 - plantDither : plantDither)) discard;
  diffuseColor.rgb = vPlantColor;)GLSL";

inline constexpr const char* kShellVertexHead =
    R"GLSL(
attribute float aShellLayer;
uniform vec4 uShellFrame;
uniform vec4 uShellSize;
uniform vec4 uFloraWind;
varying vec2 vShellAt;
varying vec2 vShellLean;
varying float vShellT;
varying float vShellPress;
varying float vShellFar;

uniform vec4 uFloraFrame;
uniform sampler2D uFloraMotion;
vec3 floraField(vec2 at) {
  vec4 t = texture2D(uFloraMotion, (at - uFloraFrame.xy) * uFloraFrame.zw);
  return vec3((t.rg * 255.0 - 128.0) / 127.0, t.b);
}
float floraGustAt(float along, float time) {
  float g = 0.5 + 0.5 * sin(time * 1.3 - along * 0.35) * sin(time * 0.47 - along * 0.13 + 1.7);
  return g * g;
}

)GLSL";

inline constexpr const char* kShellVertexBegin =
    R"GLSL(#include <begin_vertex>
  vShellT = aShellLayer;
  transformed += normal * aShellLayer * uShellSize.x;
  vec3 shellMoved = floraField(position.xz);
  vec2 shellDir = uFloraWind.yz;
  float shellGust = floraGustAt(dot(position.xz, shellDir), uFloraWind.w);
  float shellWave = sin(uFloraWind.w * 2.1 + dot(position.xz, vec2(1.3, 2.1)));
  vShellLean = (shellDir * uFloraWind.x * (0.25 + shellGust + 0.2 * shellWave) + shellMoved.xy * 1.4) * aShellLayer * aShellLayer * 0.09;
  vShellPress = shellMoved.z;
  vShellAt = position.xz;
  vShellFar = clamp((uShellSize.y - distance(cameraPosition, position)) / (uShellSize.y * 0.35), 0.0, 1.0);)GLSL";

inline constexpr const char* kShellFragmentHead =
    R"GLSL(
#define SHELL_MAX 8
uniform sampler2D uShellCells;
uniform vec4 uShellFrame;
uniform vec4 uShellSize;
uniform vec4 uShellA[SHELL_MAX];
uniform vec3 uShellLow[SHELL_MAX];
uniform vec3 uShellHigh[SHELL_MAX];
varying vec2 vShellAt;
varying vec2 vShellLean;
varying float vShellT;
varying float vShellPress;
varying float vShellFar;
float shellHash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
vec2 shellHash2(vec2 p) { return fract(sin(vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)))) * 43758.5453); }
float shellNoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(shellHash(i), shellHash(i + vec2(1.0, 0.0)), f.x), mix(shellHash(i + vec2(0.0, 1.0)), shellHash(i + vec2(1.0, 1.0)), f.x), f.y);
}
// The nearest and second-nearest stone: distance to one, the gap between them, and the nearest's own id.
vec3 shellCells(vec2 p, out float id) {
  vec2 i = floor(p), f = fract(p);
  float a = 8.0, b = 8.0;
  id = 0.0;
  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
    vec2 g = vec2(float(x), float(y));
    vec2 o = g + shellHash2(i + g) - f;
    float d = dot(o, o);
    if (d < a) { b = a; a = d; id = shellHash(i + g + 3.7); }
    else if (d < b) b = d;
  }
  return vec3(sqrt(a), sqrt(b) - sqrt(a), 0.0);
}
// How high the ground reaches here, 0..1, and a tone 0..1 for its colour.
float shellHeight(int kind, vec2 p, out float tone) {
  tone = 0.5;
  if (kind == 1) {
    vec2 c = floor(p);
    float blade = shellHash(c);
    float patch_ = shellNoise(p * 0.11);
    tone = patch_;
    return blade * (0.55 + 0.6 * patch_);
  }
  if (kind == 2) {
    float bump = shellNoise(p) * 0.6 + shellNoise(p * 2.3 + 4.1) * 0.3 + shellNoise(p * 6.1) * 0.25;
    tone = bump;
    return smoothstep(0.3, 0.86, bump);
  }
  if (kind == 3) {
    float id;
    vec3 c = shellCells(p, id);
    float size = 0.3 + 0.55 * id;
    tone = id;
    return clamp(1.0 - c.x / size, 0.0, 1.0) * (0.5 + 0.5 * id) * 1.5;
  }
  if (kind == 4) {
    float id;
    vec3 c = shellCells(p, id);
    tone = id;
    return smoothstep(0.03, 0.12, c.y) * (0.72 + 0.28 * id);
  }
  if (kind == 5) {
    float warp = shellNoise(p * 0.3) * 4.0;
    float wave = 0.5 + 0.5 * sin(p.y * 1.4 + warp + p.x * 0.3);
    tone = wave;
    return wave * wave * 0.85 + 0.1 * shellNoise(p * 3.0);
  }
  if (kind == 6) {
    float m = shellNoise(p * 0.5) * 0.7 + shellNoise(p * 1.3 + 2.0) * 0.3;
    tone = m;
    return smoothstep(0.2, 0.8, m);
  }
  if (kind == 7) {
    float bands = floor((p.y + shellNoise(p * 0.2) * 5.0) * 1.2);
    tone = shellHash(vec2(bands, 3.1));
    return 0.3 + 0.7 * tone * smoothstep(0.2, 0.7, shellNoise(p * 0.7 + bands));
  }
  float id;
  vec3 c = shellCells(p * vec2(1.0, 1.7), id);
  tone = id;
  return clamp(1.0 - c.x * 2.2, 0.0, 1.0) * (0.3 + 0.7 * id);
}
)GLSL";

inline constexpr const char* kShellFragmentMap =
    R"GLSL(
  if (vShellT > vShellFar) discard;
  vec2 shellPoint = vShellAt - vShellLean;
  vec2 shellCell = (shellPoint - uShellFrame.xy + (vec2(shellNoise(shellPoint * 3.1), shellNoise(shellPoint * 3.1 + 7.0)) - 0.5) * uShellFrame.z * 0.9) / uShellFrame.z;
  int shellMaterial = int(texelFetch(uShellCells, clamp(ivec2(floor(shellCell)), ivec2(0), ivec2(uShellFrame.w, uShellSize.w) - 1), 0).r * 255.0 + 0.5);
  vec4 shellLook = uShellA[shellMaterial];
  int shellKind = int(shellLook.x + 0.5);
  if (shellKind == 0) discard;
  vec2 shellSnap = (floor(shellPoint * uShellSize.z) + 0.5) / uShellSize.z;
  float shellTone;
  float shellReach = shellHeight(shellKind, shellSnap * shellLook.y, shellTone) * shellLook.z * (1.0 - vShellPress * 0.8 * shellLook.w);
  if (vShellT > shellReach) discard;
  float shellRise = vShellT / max(shellReach, 0.05);
  diffuseColor.rgb = mix(uShellLow[shellMaterial], uShellHigh[shellMaterial], shellRise * 0.75 + shellTone * 0.25) * (0.62 + 0.42 * shellRise);)GLSL";

}  // namespace keel::flora
