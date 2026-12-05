# KEEL look gate: character critic rubric

This rubric scores one character on its automated contact sheet, written by `body-diagnostics.ts lookSheet` and
`skyway/tools/inspect/diagnose.ts --look`.

## The sheet

The contact sheet is laid out in five rows:

1. Standing, 8-view turntable (az 0..315), neutral studio light.
2. The same turntable, under the film-light proxy (violet ambient, teal key, magenta rim).
3. Walk frames (front and 3/4), plus seated from the side.
4. Seated frames under film light, plus walk from the side.
5. The same body at 128 px (upscaled 2x), which is the size it is seen at in the game.

Every tile has an id (`T1`, `T2`, ...) and a 4x4 grid: columns `a`–`d` and rows `1`–`4`. A location is written as
`T12:b3`.

The automated diagnostics (seams, see-through holes, anatomy bands, seated pelvis, cloth stretch) already ran.
Their reds are listed with the sheet. The critic's job is what they cannot measure. The critic should confirm the
reds it can see, then hunt for anything else.

## Scores

Each category is scored 1–10. The overall score is not an average: it is capped by the worst category plus 1.
A character with a broken attachment cannot be a 7.

| Category | 10 means | 4 or below means |
|---|---|---|
| **connected parts** | Every piece reads as one body: waist, shoulders, neck, wrists and hems meet. There are no floating pieces, no bands of under-layer or background between garments, and no hollow tubes. | Any visible gap or step at the waist, armhole, neck, cuff or hem, or a piece that floats. |
| **anatomy** | Proportions sit within adult ranges for the stylisation: head:height, shoulder:hip, waist:hip, leg:height and arm length. Joints bend where the limb is. Seated, the sit bones rest on the seat, the glutes are compressed, and the thighs come out of the hips with no thigh under the buttocks. Standing, the gluteal fold is at the right height. | Legs going under the buttocks, a waist that doesn't attach, a knee bending above or below the knee, or a head or limbs clearly off-scale. |
| **garment realism** | The cloth has weight and thickness and folds where it is compressed. Hems, cuffs and collars are finished, and seams sit where a pattern puts them. Denim reads as woven and does not stretch like rubber. Nothing clips through anything. | Rubbery skin-tight shells, stretched or collapsed cloth at the bends, faceted or melted folds, or clipping. |
| **silhouette** | Readable and appealing from every turntable angle, and at 128 px. Clear negative space between arms and torso and between the legs. The character is identifiable at game size. | It reads as a blob or a stack of primitives at 128 px, or there are lumps, spikes or dents in the outline. |
| **materials** | Values separate (skin, top, bottoms, boots) under both lights. Surfaces read as their materials: skin, denim, leather, satin or knit. | Muddy values that merge at 128 px, plastic-looking skin, or flat colour fills. |

The overall score is 1–10. **The gate is 7.** Nothing goes to the owner below 7, whatever the diagnostics say.

## Defect list

Each defect is an object:

- `where`: a tile and cell, e.g. `T12:b3`. Name several when the same defect shows in several tiles.
- `category`: one of the five categories above.
- `severity`: `blocker`, `major` or `minor`.
- `what`: one sentence describing what is wrong, in body or garment terms.
- `fix`: one sentence on what would fix it, if you know.

Be adversarial. Assume the agents who built this are hoping you will pass it. The owner rated the previous Her 3/10
("her waist doesn't even fully attach to her torso", "humans don't look like this nor sit like this, her legs are going
under her ass", "anatomy of parts are not correct, clothing sucks"). Score as he would.
