import { cross, dot, len, sub, type Vec3Like } from "@keel-engine/core";

type Span = readonly [number, number];

function spanLength(xyz: ArrayLike<number>, [a, b]: Span): number {
  for (const index of [a, b]) {
    if (!Number.isInteger(index) || index < 0 || index >= xyz.length / 3) {
      throw new RangeError("A review landmark is outside the vertex buffer");
    }
  }
  return Math.hypot(xyz[3*a]! - xyz[3*b]!, xyz[3*a+1]! - xyz[3*b+1]!, xyz[3*a+2]! - xyz[3*b+2]!);
}

/** Compare the same pairs of visible mesh vertices in the reference and posed XYZ buffers.
 * Use separate groups for width, depth and length. A rigid turn or translation preserves all three.
 * Pair indices in the result identify the artwork landmarks responsible for the extremes.
 */
export function measureSpanRatios(rest: ArrayLike<number>, posed: ArrayLike<number>, pairs: readonly Span[]) {
  if (rest.length !== posed.length || rest.length % 3 || !pairs.length) {
    throw new RangeError("Expected matching XYZ buffers and at least one landmark pair");
  }
  let min = Infinity, max = -Infinity, minPair = -1, maxPair = -1;
  for (const [i, pair] of pairs.entries()) {
    const reference = spanLength(rest, pair);
    const current = spanLength(posed, pair);
    if (!Number.isFinite(reference) || reference <= 0 || !Number.isFinite(current)) {
      throw new RangeError("Review landmarks need a finite nonzero reference span and a finite posed span");
    }
    const ratio = current / reference;
    if (ratio < min) { min = ratio; minPair = i; }
    if (ratio > max) { max = ratio; maxPair = i; }
  }
  return { min, max, minPair, maxPair };
}

/** Hip, knee and ankle (or shoulder, elbow and wrist) in the same posed coordinate frame.
 * Full extension gives zero degrees. The result is unsigned; author the bend plane separately.
 */
export function jointFlexionDegrees(proximal: Vec3Like, joint: Vec3Like, distal: Vec3Like): number {
  const upper = sub(joint, proximal), lower = sub(distal, joint);
  const sine = len(cross(upper, lower)), cosine = dot(upper, lower);
  if (!Number.isFinite(sine) || !Number.isFinite(cosine) || (sine === 0 && cosine === 0)) {
    throw new RangeError("Flexion requires two finite nonzero-length segments");
  }
  return Math.atan2(sine, cosine) * 180 / Math.PI;
}

/** Sample one authored contact interval in the support's local frame. Keep the same
 * mesh landmark for the interval (sole, seat contact or shoulder). The normal points
 * out of the surface. Distances use the units of the supplied geometry. */
export function measureContactTrack(
  frames: readonly {time: number; landmark: Vec3Like}[],
  surfacePoint: Vec3Like,
  normal: Vec3Like,
) {
  const magnitude=len(normal);
  if (!frames.length || !Number.isFinite(magnitude) || !magnitude || !surfacePoint.every(Number.isFinite)) {
    throw new RangeError("Contact review requires samples and a finite support plane");
  }
  const axis:Vec3Like=[normal[0]/magnitude,normal[1]/magnitude,normal[2]/magnitude];
  const start=frames[0]!.landmark;
  let previous=-Infinity;
  const gap={distance:0,frame:0}, penetration={distance:0,frame:0}, slide={distance:0,frame:0};
  for (const [frame,{time,landmark}] of frames.entries()) {
    if (!Number.isFinite(time) || time<=previous || !landmark.every(Number.isFinite)) {
      throw new RangeError("Contact samples require increasing time and finite coordinates");
    }
    previous=time;
    const separation=dot(sub(landmark,surfacePoint),axis);
    // The cross product discards motion into/out of the surface for the slip measurement.
    const slip=len(cross(sub(landmark,start),axis));
    if (separation>gap.distance) {gap.distance=separation;gap.frame=frame;}
    if (-separation>penetration.distance) {penetration.distance=-separation;penetration.frame=frame;}
    if (slip>slide.distance) {slide.distance=slip;slide.frame=frame;}
  }
  return {gap,penetration,slide};
}
