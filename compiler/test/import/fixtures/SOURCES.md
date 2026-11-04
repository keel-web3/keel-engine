# Import fixtures

Every file here is generated: nothing was downloaded, and nothing here is anyone else's work. `make.mjs` writes them:

    node --import ./packages/recipes/tools/engine-resolve.mjs compiler/test/import/fixtures/make.mjs [--ogg]

| File | What | Made by |
| --- | --- | --- |
| tiles.png | 20 x 12 RGBA, 12 colours, soft alpha on two edges | make.mjs, through packages/import's encodePng |
| post.glb | two boxes skinned to two joints (Base, Top), two materials, one animation (Sway: Top's rotation) | make.mjs, through packages/import's buildGltf, the animation added |
| glyphs.ttf | TrueType, 96 glyphs (.notdef and ASCII 32-126), each a box or ring sized by its code, family "Keel Test Boxes" | make.mjs's own sfnt writer |
| glyphs.otf | the same boxes as CFF Type 2 charstrings in an OTTO font, family "Keel Test Boxes CFF" | make.mjs's own sfnt and CFF writer |
| tone.wav | 0.5 s at 22050 Hz, stereo PCM 16: 440 Hz left, 660 Hz right, at half scale | make.mjs |
| tone-float.wav | 0.25 s at 11025 Hz, mono IEEE float 32: 330 Hz at quarter scale | make.mjs |
| tone.ogg | tone.wav as Ogg Vorbis | ffmpeg 9.0.1's native Vorbis encoder (`-c:a vorbis -strict -2`, bitexact), from `make.mjs --ogg` on 2026-11-04 |

Licence: MIT, as the rest of this repository. tone.ogg is an encoding of tone.wav, which this script made; ffmpeg's
licence doesn't reach its output. A different ffmpeg may encode other bytes, so the test only checks what the OGG
decodes to (rate, channels, length and the tone's level), and remakes nothing.
