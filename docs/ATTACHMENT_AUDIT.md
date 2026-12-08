# Audit attachments on a KEEL character

A recipe declares which point on the drawn clothing or equipment must follow which point on the solved body. Keep the declaration with the actor's outfit, rig binding, or equipment program so the capture and runtime use the same landmark names. Use metres and local offsets measured from bind geometry.

| Attachment | Child to measure | Solved parent | Offset |
| --- | --- | --- | --- |
| Boot | Ankle seat inside the boot mesh | `foot.L` ankle joint | Zero when their origins coincide |
| Trouser cuff | Fitted anchor on the drawn cuff ring | Shin frame near the ankle | Cuff ring center measured relative to that frame |
| Upper thigh | Named seam landmark on the drawn thigh | Pelvis seam point | Measured from the pelvis socket in the fitting pose |

Use landmarks that should remain connected throughout the declared interval. For a sliding cuff or a stretching garment, use a stable fitting or attachment datum and calibrate the tolerance against approved motion. Sample each side and each expected owner separately. During an authored prop handoff, audit the grip and stow intervals against their actual owners.

## Declare anchors and audit a take

`poseSkeleton` produces world-space bone positions and row-major rotations. Convert the three columns of a rotation to world axes when an offset is nonzero. A project's renderer adapter reads the matching world point from the final mesh or transform after skinning, cloth deformation and world-matrix updates.

```ts
import { poseSkeleton, type HumanoidRig, type Place, type Pose } from "@keel-engine/entity";
import {
  auditAttachments, type AttachmentDeclaration, type AttachmentFrame, type PosedAttachmentAnchor,
} from "@keel-engine/entity/attachment-audit";

const bootFit = [{
  id: "left-boot-ankle",
  child: "boot.L.ankleSeat",
  parent: "skeleton.foot.L",
  offset: [0, 0, 0],
  toleranceM: 0.003,
}] as const satisfies readonly AttachmentDeclaration[];

interface TakeSample {
  tick: number;
  seconds: number;
  pose: Pose;
  place: Place;
}

function* reviewFrames(
  rig: HumanoidRig,
  take: Iterable<TakeSample>,
  drawAndReadBoot: (skeleton: ReturnType<typeof poseSkeleton<"humanoid">>) => PosedAttachmentAnchor | undefined,
): Iterable<AttachmentFrame> {
  for (const { tick, seconds, pose, place } of take) {
    const skeleton = poseSkeleton(rig, pose, place);
    const ankle = skeleton.bones["foot.L"];
    const m = ankle?.m;
    const renderedBoot = drawAndReadBoot(skeleton);
    yield {
      tick,
      seconds,
      anchors: {
        "skeleton.foot.L": ankle && m ? {
          p: ankle.p,
          axes: [[m[0]!, m[3]!, m[6]!], [m[1]!, m[4]!, m[7]!], [m[2]!, m[5]!, m[8]!]],
        } : undefined,
        "boot.L.ankleSeat": renderedBoot,
      },
    };
  }
}

const report = auditAttachments(bootFit, reviewFrames(fittedRig, fixedTake, captureBootSocket));
console.log(JSON.stringify(report));
if (!report.ok) process.exitCode = 1;
```

In this integration example, supply the character's actual `fittedRig`, fixed-step take and renderer adapter. An application already using `solveTwoBone` can pass the solved ankle directly after conversion to world space. Read the actual boot socket from its mesh or update result. Reading both points from the same expected transform would miss a detached boot. For other bind scales, supply the columns of the parent's full local-to-world linear transform and keep output positions in world metres.

A required attachment is checked on every supplied frame. Use `required: false` for equipment genuinely absent on some frames. The report counts skipped frames separately. An optional attachment with zero measurements gives no fit evidence. A malformed timeline or declaration throws so tooling can report a fixture error.

## Read the red report

The output schema is `keel.attachment-audit@1`. `status: "red"` and `ok: false` indicate errors. Every error names the attachment and its child/parent, the count and first failing tick, and the worst measured gap when applicable. The summary holds the worst measured gap even when it passes.

- `missing-anchor` lists absent required names. Check the actor identity, equipment visibility, and the handoff tick where ownership switches.
- `bad-anchor` lists invalid samples. Check finite coordinates, matrix updates and parent axes for local offsets.
- `attachment-gap` gives expected and actual points and `gapM`. A gap beginning at a planted or pedal-bound step can mean the requested pin is out of reach while the solve clamps the ankle. Measure requested pin residual separately and bind the equipment to the solved ankle. A gap starting only after skinning points to a separate mesh correction, offset or world transform.

Review the first and worst ticks in the ordinary camera and a close inspection lens. Check the adjacent ticks and the owner's before/after motion. Audit bone lengths and support contact independently with the existing [visual motion review guide](VISUAL_MOTION_REVIEW.md).

## Review a captured take without loading its renderer

Serialize the declarations and sampled world anchors as a JSON object with
`declarations` and `frames` arrays. Add a `label` to the take and each frame
for shot, pose or handoff names. Capture at the take's actual tick rate, with
one sample per solver step. For a camera cut, retain both adjacent ticks.

```bash
bun tools/audit_attachments.ts take.json attachment-report.json attachment-report.html
```

The HTML works offline. Inspect the coverage and worst gap on each link, then
filter the frame list to red ticks. Give the take a `videoFile` filename for an
MP4 or WebM next to the report to make ticks seek directly to the review footage. The JSON has every failed frame in
`frameIssues` as well as the summarized first and worst results. The command
returns 1 for a red take. The library accepts an optional issue callback for
tools that need the exact ticks while processing a stream.

To bind a deforming seam, use
[`buildSurfaceAttachment`](../packages/entity/src/garment/surface-attachment.ts).
Declare the subject vertex range, the carrier triangles, a joint-local window,
and a fitting reach. A mask can soften the edges of the binding, and the blend
can release into a seated or compressed shape when authored. Apply after the
carrier has been posed. Read actual vertices separately from `sampleTarget`
when auditing the seam. The unfaded target measures strain even when you
intentionally blend the seam, so use a documented tolerance for that interval.

## See joints, bend direction and attachment gaps

In the take JSON, set `skeleton` to pairs of landmark names to draw the posed
rig. For a character moving across the world, set each frame's `yaw` to its
facing in radians. The offline report can switch front, rear, side or elevated
views, scrub individual simulation ticks and seek a synchronized recording.
Use `focusTick` to open a flagged moment, `diagramLabels` to name selected
landmarks in the diagram, and `hiddenConnections` to omit redundant lines
from the drawing while keeping their measured values and errors.
Blue lines join posed joints. The square and circle show the expected and
measured attachment positions. A red connector means the gap exceeds the recipe
tolerance. The report lists failed declarations when a landmark is missing.

Add a `joints` array for object-specific bending checks. One declaration
names the `parent`, `pivot` and `child` landmarks, and sets `minDeg` and
`maxDeg`. An unsigned measurement gives degrees away from straight.
For a signed hinge, also give `hinge: { anchor, axis, sign }`. The audit
projects the bend into the plane of a supplied world axis, such as column
0 of a knee joint's frame. A zero-length segment or unavailable hinge frame
is reported as an invalid or missing measurement. Choose limits and reference
axes for the specific body, machine or prop. The flag reports a violation of
that declaration. Review the clip to judge whether its movement looks right.

## Move joined parts from the solved parent

Use `compileSocketMotion` from `@keel-engine/entity/socket-motion` to drive
a mesh origin relative to a solved parent socket. Configure a slide axis, a
rotation axis, or both, each with its own optional inclusive range. Axis
directions are parent-local. A configured channel without a range is free.
An omitted channel is locked. The returned child frame inherits the parent's
world position and axes, and the result retains the requested and applied
channel values for diagnostics. Set a channel's `source: { name, scale, bias }`
to follow a named upstream cue or joint value. Pass the source values in
`signals`; a direct `slideM` or `rotationRad` overrides that channel for a
specific fit. Scale and bias convert the signal into metres or radians.
Stops apply after this conversion.

```ts
import { compileSocketMotion } from "@keel-engine/entity/socket-motion";

const openVisor = compileSocketMotion({
  slide: { axis: [0, 1, 0], range: [0, .04] },
  rotate: { axis: [1, 0, 0] },
});
const child = openVisor(posedHelmetHinge, [0, -.03, 0], {
  slideM: cue.liftM, rotationRad: cue.tiltRad,
});
```

Use the returned position and axes to pose the part, and sample its actual
drawn anchors afterward for the audit. The existing `keel/rig/joints` recipe
continues to handle anatomical swing, twist and coupled ranges on skeletons.

## Establish a range for a recipe

1. Choose the motion the joint actually allows. A hinge needs a signed angle
   around its pivot axis. A ball joint needs a bend or separate swing and twist.
   A slider needs displacement along the rail. A garment seam can slide along
   its surface while still requiring a small gap normal to the surface.
2. Establish hard stops from the built hinge, anatomy recipe or approved
   extreme pose. Measure in its local frame using the actual rendered
   landmarks. A global plane gives misleading knee angles during a sideways
   boarding step.
3. Mark one take as reference only after reviewing it visually. Include the
   intended extremes and measure repeatability separately. Use
   `calibrateFitRange` from `@keel-engine/entity/fit-range` with the approved
   samples, the measurement allowance and the hard stops to propose a band.
4. Supply a separate validation take. The evaluator reports exact offending
   ticks and excess, leaves the proposed range unchanged and rejects a
   reference that itself crosses the hard stops. Review both ends of any
   handoff. A segmented garment may need a different contact declaration
   under compression rather than a larger tolerance for its standing fit.

To check the range from a shell, save `reference` and `validation` arrays of
`{ tick, value }` objects, plus `hardRange` and `allowance` in the same units.

```bash
bun tools/calibrate_fit_range.ts reviewed-takes.json fit-range.json
```

This keeps each validation failure in the JSON and exits with status 1 on a
red result, so a recipe build can treat the review as a test.

The Redline boarding example has two different questions. The boot socket
must follow its solved ankle. The denim overlap can slide as the hips load
onto the cushion. The unfaded attachment target is a strain diagnostic during
that transition, so a large distance there warrants inspecting the drawn seam
and the allowed slide as separate measurements.

## Move flexible accessories with the world

Flexible accessories can share a `FlexibleLineRecipe` from
`@keel-engine/entity/flexible-line`. Start with the metal, fibre or elastic
profile and override mass per metre, axial rigidity, minimum bend radius, velocity drag or contact
friction for the actual piece. The scene owns gravity and its medium drag.
The necklace solver expresses gravity and wearer acceleration in torso space,
applies tensile constraints to each link and respects collar contact guides.
Slack links carry no compression force.

The solver exposes the estimated peak tensile force in newtons, its link
index, maximum fractional stretch and whether the force crossed the recipe's
review threshold. Supply known material or fixture limits before using them
as a gate. Contact clearance, the rendered pendant and the visible necklace
silhouette remain separate evidence.

```ts
const chain = {
  material: "metal",
  massPerM: .012,
  axialRigidityN: 340,
  velocityDragPerS: 5.6,
  reviewTensionN: .3,
} as const;

const lunarStage = { gravity: [0, -1.62, 0], mediumDragPerS: 0 } as const;
// SKYWAY uses the same world value to settle and pose the equipped piece.
driver.setNecklaceWorld(lunarStage);
```


For an exposed garment panel, `settlePinnedFabric` from
`@keel-engine/entity/garment/pinned-fabric` takes the actual indexed mesh,
an unscaled body contact field, gravity in the same frame, per-vertex
mobility, a fit clearance and a travel allowance. Zero mobility marks sewn
or pinned edges. This is a rest fit, which an existing skeleton or cloth
solver can then carry through motion. SKYWAY applies it to the men's tee
front and holds the measured neckline and sleeve seams.

Use `sizing: "physical"` on a necklace to keep its authored loop length
in metres across wearers. Omit it for a chart-sized piece that scales with
the wearer. Test a short physical piece for infeasible fit using the
reported strain and contact clearance.

Build contact from surfaces the chosen clothing layer actually exposes.
`buildRadialContact` reads the neck mesh cross-section.
`buildRadialRibbonContact` reads a sewn ring's rendered centre profile
and thickness. Place the ribbon in the garment collision layer for an
over-shirt fit and use the underlayer and garment coverage for a tucked
fit. Sampling against a hidden torso shell can create false support and
lift the chain off the rendered shoulder. Compare front, side, and rear
views of the same fit with and without the accessory. A full wrap and clear
simulation nodes can still have floating segments or drawn links that
intersect between sample points.

### Attach orientation as well as position

For rigid gear, add `rotationToleranceDeg` to the connection and record
the child and parent bases at every sampled tick. Read the child basis
from the drawn boot, handle or prop. Read its parent basis from the
independently resolved foot, joint or anchor frame. Sampling position
alone can miss a rigid item which stops following a turn.

For an intentionally angled fit, supply `rotationOffset` as three
parent-local basis columns. Use the same right-handed local axes on both
anchors. Nonuniform scale in a basis is separated from rotation. Reflected
and skewed columns are invalid. At each tick the audit reports distance
in metres and residual orientation in degrees. The inspector draws the
expected directions as dashed rays and the rendered directions as solid rays.
The shorter up ray shows roll when the forward rays overlap.

### Nested recipe joints

Import `compileSocketRig` from `@keel-engine/entity/socket-motion` for a
part hierarchy. Each part supplies its id and parent-local bind frame,
with optional independently stopped translation and rotation channels.
The parent id is optional for a part directly attached to the solved
root. The compiler orders parents before children and rejects missing
parents, cycles, and invalid bind bases. Feed the actual actor or mount
frame to the compiled rig and put each named part's evaluated transform
on its mesh. A dependent display, thumb control, or contact point then
inherits its parent's motion. A single part can still use
`compileSocketMotion`. Use attachment auditing on independent rendered
samples after posing.

## Compare joint surfaces between bind and pose

Use `auditJointSurface` from `@keel-engine/entity/joint-audit` when joint
positions pass but the posed mesh shows a fold, flattening, or stretch. Give
it matching indexed bind and posed positions in the same units, a bind-local
center and radius, and the part's declared limits. The report compares
dihedral angles across adjacent triangles and the ratio of posed edge length
to bind edge length. A pre-existing crease stays part of the bind reference.
The worst new bend includes the two vertex indices so a capture tool can
mark that exact edge.

Choose the radius around the deforming part and use representative poses
approved for that material and body range. Record the ratios and added bends
in unloaded, normal-use, and high-flex poses. Set the limits from acceptable
poses and confirm the same limits flag a known collapse or fold. Cloth,
skin, and rigid parts can use different tolerances. A projected overlap
between separate meshes still needs a seam or layer audit.
