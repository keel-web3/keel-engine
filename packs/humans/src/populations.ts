// packs/humans: proportion bands (SKYWAY SYSTEM.md §8) for @keel-engine/entity/proportion. Adults from ANSUR II
// (the band per sex), segment splits from Drillis & Contini where ANSUR has no joint-centre landmark, one child band
// from the WHO 2007 / CDC 2000 growth references with Snyder 1977 and Fredriks 2005 for the segment fractions.
//
// Adult rows are read from the ANSUR II percentile table (P5 / P50 / P95 by sex, ergoassessment.cam's ANSUR II data
// explorer, checked 2026-12-05): mean = the median, SD = (P95 - P5) / 3.29; stature's mean and SD from the same site's
// height table. Rows with no ANSUR landmark are derived from verified rows (said so per row) or flagged unverified, which
// floors their validate findings at amber. Correlations with stature (rho) and group strengths are model estimates, not
// survey values (ANSUR II's correlation tables were not checked). The child band is unverified (its tables are PDF / XLSX only). Links make the rig's chain exact: ankle + shank =
// knee, knee + thigh = hip joint, hip joint + hip-to-acromion + acromion-to-crown = stature, neck + head = acromion to
// crown, sitting height = hip-to-acromion + acromion-to-crown + seat-to-hip.
import type { Pack } from "@keel-engine/entity/character-catalogue";
import type { Link, Population, RatioCheck, SegmentBand } from "@keel-engine/entity";
import { linkRow, percentileRow, ratioRow, rowAt, segmentRow, solveProportions } from "@keel-engine/entity";
import type { Drivers, ProportionRecord } from "@keel-engine/entity";

export const HUMAN_SOURCES = {
  AN: "Gordon CC et al. 2012 Anthropometric Survey of U.S. Army Personnel (ANSUR II): Methods and Summary Statistics. NATICK/TR-15/007, US Army Natick Soldier RD&E Center, 2014",
  DC: "Drillis R, Contini R. Body Segment Parameters, Report 1166-03, NYU 1966; as tabulated in Winter DA, Biomechanics and Motor Control of Human Movement, 4th ed., Wiley 2009, Fig. 4.1",
  WHO: "de Onis M et al. Development of a WHO growth reference for school-aged children and adolescents. Bull World Health Organ 2007;85:660-667 (height-for-age, 6.0 y)",
  CDC: "Kuczmarski RJ et al. 2000 CDC Growth Charts for the United States: Methods and Development. Vital Health Stat 11(246), 2002 (stature-for-age, 6.0 y)",
  SN: "Snyder RG et al. Anthropometry of Infants, Children, and Youths to Age 18 for Product Safety Design. UM-HSRI-77-17, University of Michigan HSRI, 1977",
  FR: "Fredriks AM et al. Nationwide age references for sitting height, leg length, and sitting height/height ratio. Arch Dis Child 2005;90:807-812",
} as const;

const GROUPS = { leg: 0.55, trunk: 0.35, arm: 0.5, breadth: 0.45, head: 0.3, soft: 0.6 };
const LINKS = (): Link[] => [
  linkRow("knee", { kneeHeight: 1, ankleHeight: -1, shank: -1 }, "knee joint height = ankle height + shank"),
  linkRow("hip", { hipJointHeight: 1, kneeHeight: -1, thigh: -1 }, "hip joint height = knee joint height + thigh"),
  linkRow("stature", { stature: 1, hipJointHeight: -1, hipToAcromion: -1, acromionToCrown: -1 }, "stature = hip joint height + hip-to-acromion + acromion-to-crown"),
  linkRow("crown", { acromionToCrown: 1, neck: -1, headHeight: -1 }, "acromion-to-crown = neck + head height"),
  linkRow("sitting", { sittingHeight: 1, hipToAcromion: -1, acromionToCrown: -1, seatToHip: -1 }, "sitting height = hip-to-acromion + acromion-to-crown + seat-to-hip"),
];
const RATIOS = (): RatioCheck[] => [
  ratioRow("crotch-stature", "crotch height : stature", { crotchHeight: 1 }, { stature: 1 }),
  ratioRow("sitting-stature", "sitting height : stature", { sittingHeight: 1 }, { stature: 1 }),
  ratioRow("armspan-stature", "arm span : stature", { armSpan: 1 }, { stature: 1 }),
  ratioRow("thigh-shank", "thigh : shank", { thigh: 1 }, { shank: 1 }),
  ratioRow("forearm-upperarm", "forearm : upper arm", { forearm: 1 }, { upperArm: 1 }),
  ratioRow("head-stature", "head height : stature", { headHeight: 1 }, { stature: 1 }),
  ratioRow("legs-trunk", "hip joint height : hip-to-crown", { hipJointHeight: 1 }, { hipToAcromion: 1, acromionToCrown: 1 }),
];

/** A published percentile row (P5 / P50 / P95 in mm), its file:line the data line. */
const pr = (...a: Parameters<typeof percentileRow>): SegmentBand => ({ ...percentileRow(...a), at: rowAt(2) });
const TABLE = "ergoassessment.cam ANSUR II data explorer, \"All 134 ANSUR II measurements\" table (https://ergoassessment.cam/ansur-2-data-explorer/, read 2026-12-05)";

/** The record's segment ids for a person (what body / skeleton generators read). */
export const HUMAN_SEGMENTS = ["stature", "ankleHeight", "shank", "kneeHeight", "thigh", "hipJointHeight", "crotchHeight", "sittingHeight", "seatToHip", "hipToAcromion", "acromionToCrown", "neck", "headHeight", "upperArm", "forearm", "hand", "armSpan", "foot", "biacromial", "hipBreadth", "waistBreadth", "buttockDepth", "mass", "thighThicknessSitting", "thighCircumference", "lowerThighCircumference", "hipBreadthSitting", "kneeHeightSitting", "buttockKneeLength", "buttockPoplitealLength"] as const;

const H_C6 = 1.155;
/** child rows: fraction of the mean stature, SD in mm; none checked (the WHO / CDC / Snyder / Fredriks tables are PDF and XLSX only) */
const C = (id: string, label: string, kind: SegmentBand["kind"], frac: number, sdMm: number, rho: number, group: string | undefined, source: string): SegmentBand =>
  ({ ...segmentRow(H_C6, id, label, kind, frac, sdMm, rho, group, source, { unverified: "child tables (WHO 2007 / CDC 2000 / Snyder 1977 / Fredriks 2005) not checked: published as PDF / XLSX only" }), at: rowAt(2) });

export const HUMAN_FEMALE_ADULT: Population = {
  id: "human.female.adult", title: "Adult woman (ANSUR II female)", species: "human", sex: "female", age: "adult", years: [17, 58], size: "stature",
  groups: GROUPS, sources: HUMAN_SOURCES, links: LINKS(), ratios: RATIOS(),
  segments: [
    { ...segmentRow(1.6285, "stature", "stature (barefoot)", "size", 1, 64.2, 1, undefined, "AN stature", { verified: `${TABLE}, height percentile table, women: mean 162.8 cm, SD 6.4 cm` }), at: rowAt(1) },
    pr("ankleHeight", "ankle joint height (lateral malleolus)", "height", 54, 63, 71, 0.45, "leg", "AN lateral malleolus height", { verified: `${TABLE}, women row "Ankle bone height (Lateral malleolus)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "shank", label: "shank (knee joint line to ankle)", kind: "length", mean: 0.3740, sd: 0.0207, rho: 0.8, group: "leg", source: "AN tibiale height - lateral malleolus height", derived: "tibiale height - lateral malleolus height (both verified rows); SD estimated", at: rowAt(1) },
    pr("kneeHeight", "knee joint line height (tibiale)", "height", 399, 437, 479, 0.85, "leg", "AN tibiale height", { verified: `${TABLE}, women row "Shin top height (Tibiale)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "thigh", label: "thigh (hip joint to knee joint line)", kind: "length", mean: 0.4070, sd: 0.0264, rho: 0.78, group: "leg", source: "AN trochanterion height - tibiale height", derived: "trochanterion height - tibiale height (both verified rows); SD estimated", at: rowAt(1) },
    pr("hipJointHeight", "hip joint (trochanterion) height", "height", 774, 844, 919, 0.9, "leg", "AN trochanterion height", { verified: `${TABLE}, women row "Hip joint height (Trochanterion)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("crotchHeight", "crotch height", "height", 712, 780, 857, 0.85, "leg", "AN crotch height", { verified: `${TABLE}, women row "Crotch height" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("sittingHeight", "sitting height", "height", 803, 857, 912, 0.8, "trunk", "AN sitting height", { verified: `${TABLE}, women row "Sitting height" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "seatToHip", label: "seat surface to hip joint (sitting)", kind: "height", mean: 0.0725, sd: 0.012, rho: 0.3, group: "trunk", source: "AN sitting height - acromial height + trochanterion height - (stature - acromial height)", derived: "sitting height - hip-to-acromion - acromion-to-crown (verified rows); SD estimated", at: rowAt(1) },
    { id: "hipToAcromion", label: "hip joint to acromion (vertical)", kind: "length", mean: 0.4880, sd: 0.035, rho: 0.7, group: "trunk", source: "AN acromial height - trochanterion height", derived: "acromial height - trochanterion height (both verified rows); SD estimated", at: rowAt(1) },
    { id: "acromionToCrown", label: "acromion to crown (vertical)", kind: "length", mean: 0.2965, sd: 0.015, rho: 0.45, group: "head", source: "AN stature - acromial height", derived: "stature mean - acromial height (both verified rows); SD estimated", at: rowAt(1) },
    { id: "neck", label: "acromion line to chin (vertical)", kind: "length", mean: 0.0848, sd: 0.01, rho: .25, group: "head", source: "AN acromion-to-crown - DC head height", unverified: "acromion-to-crown minus the Drillis-Contini head height, which is not in ANSUR II", at: rowAt(1) },
    { ...segmentRow(1.6285, "headHeight", "head height (vertex to menton)", "length", .130, 8, .35, "head", "DC head height .130 H", { unverified: "ANSUR II has no vertex-to-menton height (its head length, 19.0 cm, is glabella to back of head); the Drillis-Contini .130 H figure is not checked against Winter Fig. 4.1" }), at: rowAt(1) },
    pr("upperArm", "upper arm (acromion to radiale)", "length", 283, 311, 340, 0.8, "arm", "AN acromion-radiale length", { verified: `${TABLE}, women row "Upper arm length (Acromion-radiale)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("forearm", "forearm (radiale to stylion)", "length", 218, 240, 268, 0.75, "arm", "AN radiale-stylion length", { verified: `${TABLE}, women row "Forearm length (Radiale-stylion)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hand", "hand length", "length", 165, 180, 199, 0.7, "arm", "AN hand length", { verified: `${TABLE}, women row "Hand length" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("armSpan", "arm span, fingertip to fingertip", "length", 1529, 1657, 1803, 0.85, "arm", "AN span", { verified: `${TABLE}, women row "Arm span (Span)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("foot", "foot length", "length", 226, 246, 268, 0.75, undefined, "AN foot length", { verified: `${TABLE}, women row "Foot length" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("biacromial", "shoulder breadth (biacromial)", "breadth", 335, 365, 396, 0.45, "breadth", "AN biacromial breadth", { verified: `${TABLE}, women row "Shoulder width, bone to bone (Biacromial breadth)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hipBreadth", "hip breadth (standing)", "breadth", 311, 353, 400, 0.4, "breadth", "AN hip breadth, standing", { verified: `${TABLE}, women row "Hip width, standing (Hip breadth, standing)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("waistBreadth", "waist breadth", "breadth", 250, 298, 356, 0.25, "breadth", "AN waist breadth", { verified: `${TABLE}, women row "Waist width (Waist breadth)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockDepth", "buttock surface behind the hip joint (standing), half the buttock depth", "depth", 98, 115.5, 138.5, .20, "breadth", "AN buttock depth, halved", { derived: `half of ${TABLE}, women row "Buttock depth" (P5 / P50 / P95 halved); the hip joint is assumed mid-depth` }),
    { id: "mass", label: "body mass (kg)", kind: "mass", mean: 66.8, sd: 10.88, rho: .5, group: "breadth", source: "AN weight", verified: `${TABLE}, women row "Weight kg" (P5 51.3 / P50 66.8 / P95 87.1); mean = median, SD = (P95 - P5) / 3.29 (the real distribution is right-skewed: the normal under-reads the heavy tail)`, at: rowAt(1) },
    pr("thighThicknessSitting", "thigh thickness, sitting (seat to thigh top)", "depth", 145, 167, 191, 0.25, "soft", "AN thigh clearance", { verified: `${TABLE}, women row "Thigh thickness, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("thighCircumference", "thigh circumference (gluteal furrow)", "breadth", 527, 613, 711, 0.25, "soft", "AN thigh circumference", { verified: `${TABLE}, women row "Thigh circumference" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("lowerThighCircumference", "lower thigh circumference (above the knee)", "breadth", 347, 398, 465, 0.25, "soft", "AN lower thigh circumference", { verified: `${TABLE}, women row "Lower thigh circumference" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hipBreadthSitting", "hip breadth, sitting", "breadth", 348, 397, 456, 0.35, "soft", "AN hip breadth, sitting", { verified: `${TABLE}, women row "Hip width, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("kneeHeightSitting", "knee height, sitting (floor to knee top)", "height", 469, 510, 557, 0.85, "leg", "AN knee height, sitting", { verified: `${TABLE}, women row "Knee height, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockKneeLength", "buttock to front of knee (sitting)", "length", 541, 589, 646, 0.8, "leg", "AN buttock-knee length", { verified: `${TABLE}, women row "Buttock to knee" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockPoplitealLength", "buttock to back of knee (sitting)", "length", 441, 483, 535, 0.75, "leg", "AN buttock-popliteal length", { verified: `${TABLE}, women row "Buttock to back of knee" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
  ],
};

export const HUMAN_MALE_ADULT: Population = {
  id: "human.male.adult", title: "Adult man (ANSUR II male)", species: "human", sex: "male", age: "adult", years: [17, 58], size: "stature",
  groups: GROUPS, sources: HUMAN_SOURCES, links: LINKS(), ratios: RATIOS(),
  segments: [
    { ...segmentRow(1.7564, "stature", "stature (barefoot)", "size", 1, 68.6, 1, undefined, "AN stature", { verified: `${TABLE}, height percentile table, men: mean 175.6 cm, SD 6.9 cm` }), at: rowAt(1) },
    pr("ankleHeight", "ankle joint height (lateral malleolus)", "height", 64, 73, 83, 0.45, "leg", "AN lateral malleolus height", { verified: `${TABLE}, men row "Ankle bone height (Lateral malleolus)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "shank", label: "shank (knee joint line to ankle)", kind: "length", mean: 0.3940, sd: 0.0225, rho: 0.8, group: "leg", source: "AN tibiale height - lateral malleolus height", derived: "tibiale height - lateral malleolus height (both verified rows); SD estimated", at: rowAt(1) },
    pr("kneeHeight", "knee joint line height (tibiale)", "height", 426, 467, 513, 0.85, "leg", "AN tibiale height", { verified: `${TABLE}, men row "Shin top height (Tibiale)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "thigh", label: "thigh (hip joint to knee joint line)", kind: "length", mean: 0.4320, sd: 0.0294, rho: 0.78, group: "leg", source: "AN trochanterion height - tibiale height", derived: "trochanterion height - tibiale height (both verified rows); SD estimated", at: rowAt(1) },
    pr("hipJointHeight", "hip joint (trochanterion) height", "height", 824, 899, 985, 0.9, "leg", "AN trochanterion height", { verified: `${TABLE}, men row "Hip joint height (Trochanterion)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("crotchHeight", "crotch height", "height", 771, 845, 925, 0.85, "leg", "AN crotch height", { verified: `${TABLE}, men row "Crotch height" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("sittingHeight", "sitting height", "height", 860, 918, 977, 0.8, "trunk", "AN sitting height", { verified: `${TABLE}, men row "Sitting height" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    { id: "seatToHip", label: "seat surface to hip joint (sitting)", kind: "height", mean: 0.0606, sd: 0.012, rho: 0.3, group: "trunk", source: "AN sitting height - acromial height + trochanterion height - (stature - acromial height)", derived: "sitting height - hip-to-acromion - acromion-to-crown (verified rows); SD estimated", at: rowAt(1) },
    { id: "hipToAcromion", label: "hip joint to acromion (vertical)", kind: "length", mean: 0.5400, sd: 0.0378, rho: 0.7, group: "trunk", source: "AN acromial height - trochanterion height", derived: "acromial height - trochanterion height (both verified rows); SD estimated", at: rowAt(1) },
    { id: "acromionToCrown", label: "acromion to crown (vertical)", kind: "length", mean: 0.3174, sd: 0.015, rho: 0.45, group: "head", source: "AN stature - acromial height", derived: "stature mean - acromial height (both verified rows); SD estimated", at: rowAt(1) },
    { id: "neck", label: "acromion line to chin (vertical)", kind: "length", mean: 0.0891, sd: 0.01, rho: .25, group: "head", source: "AN acromion-to-crown - DC head height", unverified: "acromion-to-crown minus the Drillis-Contini head height, which is not in ANSUR II", at: rowAt(1) },
    { ...segmentRow(1.7564, "headHeight", "head height (vertex to menton)", "length", .130, 8, .35, "head", "DC head height .130 H", { unverified: "ANSUR II has no vertex-to-menton height (its head length, 20.0 cm, is glabella to back of head); the Drillis-Contini .130 H figure is not checked against Winter Fig. 4.1" }), at: rowAt(1) },
    pr("upperArm", "upper arm (acromion to radiale)", "length", 307, 335, 365, 0.8, "arm", "AN acromion-radiale length", { verified: `${TABLE}, men row "Upper arm length (Acromion-radiale)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("forearm", "forearm (radiale to stylion)", "length", 244, 267, 295, 0.75, "arm", "AN radiale-stylion length", { verified: `${TABLE}, men row "Forearm length (Radiale-stylion)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hand", "hand length", "length", 177, 193, 210, 0.7, "arm", "AN hand length", { verified: `${TABLE}, men row "Hand length" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("armSpan", "arm span, fingertip to fingertip", "length", 1680, 1812, 1957, 0.85, "arm", "AN span", { verified: `${TABLE}, men row "Arm span (Span)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("foot", "foot length", "length", 250, 271, 293, 0.75, undefined, "AN foot length", { verified: `${TABLE}, men row "Foot length" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("biacromial", "shoulder breadth (biacromial)", "breadth", 384, 415, 447, 0.45, "breadth", "AN biacromial breadth", { verified: `${TABLE}, men row "Shoulder width, bone to bone (Biacromial breadth)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hipBreadth", "hip breadth (standing)", "breadth", 308, 344, 387, 0.4, "breadth", "AN hip breadth, standing", { verified: `${TABLE}, men row "Hip width, standing (Hip breadth, standing)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("waistBreadth", "waist breadth", "breadth", 272, 325, 385, 0.25, "breadth", "AN waist breadth", { verified: `${TABLE}, men row "Waist width (Waist breadth)" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockDepth", "buttock surface behind the hip joint (standing), half the buttock depth", "depth", 102, 123, 145.5, .20, "breadth", "AN buttock depth, halved", { derived: `half of ${TABLE}, men row "Buttock depth" (P5 / P50 / P95 halved); the hip joint is assumed mid-depth` }),
    { id: "mass", label: "body mass (kg)", kind: "mass", mean: 84.6, sd: 14.07, rho: .5, group: "breadth", source: "AN weight", verified: `${TABLE}, men row "Weight kg" (P5 64.4 / P50 84.6 / P95 110.7); mean = median, SD = (P95 - P5) / 3.29 (the real distribution is right-skewed: the normal under-reads the heavy tail)`, at: rowAt(1) },
    pr("thighThicknessSitting", "thigh thickness, sitting (seat to thigh top)", "depth", 157, 180, 207, 0.25, "soft", "AN thigh clearance", { verified: `${TABLE}, men row "Thigh thickness, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("thighCircumference", "thigh circumference (gluteal furrow)", "breadth", 532, 624, 723, 0.25, "soft", "AN thigh circumference", { verified: `${TABLE}, men row "Thigh circumference" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("lowerThighCircumference", "lower thigh circumference (above the knee)", "breadth", 359, 408, 463, 0.25, "soft", "AN lower thigh circumference", { verified: `${TABLE}, men row "Lower thigh circumference" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("hipBreadthSitting", "hip breadth, sitting", "breadth", 333, 378, 431, 0.35, "soft", "AN hip breadth, sitting", { verified: `${TABLE}, men row "Hip width, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("kneeHeightSitting", "knee height, sitting (floor to knee top)", "height", 509, 553, 602, 0.85, "leg", "AN knee height, sitting", { verified: `${TABLE}, men row "Knee height, sitting" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockKneeLength", "buttock to front of knee (sitting)", "length", 569, 617, 669, 0.8, "leg", "AN buttock-knee length", { verified: `${TABLE}, men row "Buttock to knee" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
    pr("buttockPoplitealLength", "buttock to back of knee (sitting)", "length", 459, 502, 548, 0.75, "leg", "AN buttock-popliteal length", { verified: `${TABLE}, men row "Buttock to back of knee" (P5 / P50 / P95); mean = median, SD = (P95 - P5) / 3.29` }),
  ],
};

/** Six-year-olds, sexes pooled (the sexes differ by < 1 cm at this age). */
export const HUMAN_CHILD_6: Population = {
  id: "human.any.child-6", title: "Child, 6 years (WHO 2007 / CDC 2000)", species: "human", sex: "any", age: "child-6", years: [6, 7], size: "stature",
  groups: GROUPS, sources: HUMAN_SOURCES, links: LINKS(), ratios: RATIOS().filter((r) => r.id !== "armspan-stature"),
  segments: [
    C("stature", "stature (barefoot)", "size", 1, 49, 1, undefined, "WHO height-for-age 6.0 y, boys 116.0 / girls 115.1 cm, SD ~4.9 cm (CDC 2000 agrees within 1 cm)"),
    C("ankleHeight", "ankle joint height", "height", .045, 4, .40, "leg", "SN ankle height"),
    C("shank", "shank", "length", .208, 12, .80, "leg", "SN knee height - ankle height"),
    C("kneeHeight", "knee joint centre height", "height", .253, 13, .85, "leg", "SN knee height"),
    C("thigh", "thigh", "length", .222, 13, .78, "leg", "SN trochanter height - knee height"),
    C("hipJointHeight", "hip joint height", "height", .475, 25, .90, "leg", "SN trochanteric height; FR leg length = stature - sitting height"),
    C("crotchHeight", "crotch height", "height", .425, 25, .85, "leg", "SN crotch height"),
    C("sittingHeight", "sitting height", "height", .555, 22, .80, "trunk", "FR sitting height / height ratio ~.555 at 6 y"),
    C("seatToHip", "seat surface to hip joint (sitting)", "height", .030, 5, .30, "trunk", "FR sitting height - (stature - hip joint height)"),
    C("hipToAcromion", "hip joint to acromion", "length", .305, 15, .70, "trunk", "SN shoulder height - trochanter height"),
    C("acromionToCrown", "acromion to crown", "length", .220, 10, .45, "head", "SN stature - shoulder height"),
    C("neck", "acromion line to chin", "length", .052, 6, .25, "head", "SN acromion-to-crown - head height"),
    C("headHeight", "head height (vertex to menton)", "length", .168, 7, .35, "head", "SN head height"),
    C("upperArm", "upper arm", "length", .180, 10, .80, "arm", "SN shoulder-elbow length"),
    C("forearm", "forearm", "length", .143, 9, .75, "arm", "SN elbow-wrist length"),
    C("hand", "hand length", "length", .110, 6, .70, "arm", "SN hand length"),
    C("foot", "foot length", "length", .155, 9, .75, undefined, "SN foot length"),
    C("biacromial", "shoulder breadth", "breadth", .225, 14, .45, "breadth", "SN shoulder breadth"),
    C("hipBreadth", "hip breadth", "breadth", .175, 13, .40, "breadth", "SN hip breadth"),
    C("waistBreadth", "waist breadth", "breadth", .160, 14, .25, "breadth", "SN waist breadth"),
    { id: "mass", label: "body mass (kg)", kind: "mass", mean: 20.5, sd: 3, rho: .6, source: "WHO weight-for-age 6.0 y (~20.5 kg)", unverified: "WHO / CDC weight tables are PDF / XLSX only; not checked", at: rowAt(1) },
  ],
};

export const HUMAN_POPULATIONS: readonly Population[] = [HUMAN_FEMALE_ADULT, HUMAN_MALE_ADULT, HUMAN_CHILD_6];
export const humanPopulation = (sex: "female" | "male" | "child-6"): Population => (sex === "female" ? HUMAN_FEMALE_ADULT : sex === "male" ? HUMAN_MALE_ADULT : HUMAN_CHILD_6);

/** What packs/humans registers in the character catalogue (and, as keel/catalogue.json, in catalog/catalog.json). */
export const HUMANS_CATALOGUE: Pack = { id: "packs/humans", owner: "packs/humans", version: "1.0.0", description: "proportion bands for people: adult woman and man (ANSUR II), child of six (WHO 2007 / CDC 2000)", populations: HUMAN_POPULATIONS };

/** A person's segment record: sex band (or the child band), stature in metres, a seed for the residual (null: the
 * expected body), any segment drivers. The body / skeleton generators read seg.* (metres) from this only. */
export const solveHuman = (band: "female" | "male" | "child-6", stature: number, seed: string | number | null = null, drivers: Drivers = {}): ProportionRecord =>
  solveProportions({ ...drivers, stature }, humanPopulation(band), seed);
