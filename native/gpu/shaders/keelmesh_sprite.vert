#version 450
// A specimen sprite (keel/sprite.hpp, the cartridge's art compiler run live) placed in the mesh pass's picture after the meshes:
// one quad at a whole-pixel rectangle, at its anchor's depth (the particles' convention: 0.5 + forward distance / range), so
// the room in front of it (a case's front frame) hides it and what is behind it (the case's back) doesn't.
layout(location = 0) in vec3 aPos;  // ndc x, ndc y, depth 0..1
layout(location = 1) in vec2 aUv;
layout(location = 0) out vec2 vUv;
void main() {
  vUv = aUv;
  gl_Position = vec4(aPos.xy, aPos.z, 1.0);
}
