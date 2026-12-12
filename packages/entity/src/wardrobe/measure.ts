// Wardrobe spike (P1): body measurements. Everything a pattern program reads about a body comes from here, so a
// different body re-runs the patterns instead of stretching a mesh (made-to-measure, GarmentCode's idea).
//
// Units: metres for skeleton lengths and heights, centimetres for girths (a tailor's tape). y up, z forward, +x the
// wearer's left. Heights are standing, barefoot, from the floor.

export interface BodyMeasurements {
  /** Barefoot, floor to the top of the skull. */
  readonly stature: number;
  // ---- skeleton (m)
  /** Hip joints' height and half spacing. */
  readonly hipY: number;
  readonly hipHalf: number;
  readonly thigh: number;
  readonly shin: number;
  /** Shoulder joints (glenohumeral) height and half spacing. */
  readonly shoulderY: number;
  readonly shoulderHalf: number;
  readonly upperArm: number;
  /** Elbow to wrist. */
  readonly forearm: number;
  /** Base of the neck (C7 / the clavicles' notch average). */
  readonly neckBaseY: number;
  // ---- girths (cm)
  readonly neck: number;
  readonly bust: number;
  readonly underbust: number;
  readonly waist: number;
  readonly hip: number;
  readonly bicep: number;
  readonly wrist: number;
  /** Acromion to acromion across the back (cm). */
  readonly shoulderWidth: number;
}

/** Her (SKYWAY): the film's own joint lengths (skyway cars/seat-fit.ts FILM_BODY.her, built at 1.588 m), scaled to her
 *  stated barefoot stature, 1.653 m (HER_STATURE). The girths are a size S/M woman at that height (ASTM D5585-style
 *  proportions); FILM_BODY carries no girths, so these are the pattern's only assumed numbers. */
export function herMeasurements(stature = 1.653): BodyMeasurements {
  const FILM = { stature: 1.588, thigh: 0.419, shin: 0.457, shoulder: 0.4, shoulderHalfWidth: 0.172, upperArm: 0.318, forearm: 0.327 };
  const k = stature / FILM.stature, g = stature / 1.653;
  const ankle = 0.039 * stature;
  const hipY = ankle + (FILM.thigh + FILM.shin) * k;
  const shoulderY = hipY + FILM.shoulder * k;
  return {
    stature,
    hipY, hipHalf: 0.09 * k, thigh: FILM.thigh * k, shin: FILM.shin * k,
    shoulderY, shoulderHalf: FILM.shoulderHalfWidth * k,
    upperArm: FILM.upperArm * k * 0.92,
    // FILM_BODY's forearm is elbow to the grip's centre; the wrist is ~3/4 of the way.
    forearm: FILM.forearm * k * 0.76,
    neckBaseY: shoulderY + 0.032 * k,
    neck: 33.5 * g, bust: 88 * g, underbust: 74 * g, waist: 68 * g, hip: 95 * g, bicep: 26.5 * g, wrist: 15 * g,
    shoulderWidth: 37.5 * g,
  };
}

/** A different body, to prove the patterns re-run: a taller, broader frame. */
export function altMeasurements(): BodyMeasurements {
  const b = herMeasurements(1.74);
  return { ...b, bust: 96, underbust: 80, waist: 76, hip: 101, bicep: 29, neck: 35, shoulderWidth: 40 };
}
