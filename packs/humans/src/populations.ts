// packs/humans: proportion bands (SKYWAY SYSTEM.md §8) for @keel-engine/entity/proportion. Adults from ANSUR II
// (the band per sex), segment splits from Drillis & Contini where ANSUR has no joint-centre landmark, one child band
// from the WHO 2007 / CDC 2000 growth references with Snyder 1977 and Fredriks 2005 for the segment fractions.
//
// Each row: id, label, kind, mean as a fraction of the population's mean stature, SD in mm, correlation with stature,
// residual group, "<source> <variable>". Values are transcribed from the cited summary tables (rounded), not recomputed
// from raw data: check each against its table before a release pin. Links make the rig's chain exact: ankle + shank =
// knee, knee + thigh = hip joint, hip joint + hip-to-acromion + acromion-to-crown = stature, neck + head = acromion to
// crown, sitting height = hip-to-acromion + acromion-to-crown + seat-to-hip.
import type { Pack } from "@keel-engine/entity/character-catalogue";
import type { Link, Population, RatioCheck, SegmentBand } from "@keel-engine/entity";
import { linkRow, ratioRow, rowAt, segmentRow, solveProportions } from "@keel-engine/entity";
import type { Drivers, ProportionRecord } from "@keel-engine/entity";

export const HUMAN_SOURCES = {
  AN: "Gordon CC et al. 2012 Anthropometric Survey of U.S. Army Personnel (ANSUR II): Methods and Summary Statistics. NATICK/TR-15/007, US Army Natick Soldier RD&E Center, 2014",
  DC: "Drillis R, Contini R. Body Segment Parameters, Report 1166-03, NYU 1966; as tabulated in Winter DA, Biomechanics and Motor Control of Human Movement, 4th ed., Wiley 2009, Fig. 4.1",
  WHO: "de Onis M et al. Development of a WHO growth reference for school-aged children and adolescents. Bull World Health Organ 2007;85:660-667 (height-for-age, 6.0 y)",
  CDC: "Kuczmarski RJ et al. 2000 CDC Growth Charts for the United States: Methods and Development. Vital Health Stat 11(246), 2002 (stature-for-age, 6.0 y)",
  SN: "Snyder RG et al. Anthropometry of Infants, Children, and Youths to Age 18 for Product Safety Design. UM-HSRI-77-17, University of Michigan HSRI, 1977",
  FR: "Fredriks AM et al. Nationwide age references for sitting height, leg length, and sitting height/height ratio. Arch Dis Child 2005;90:807-812",
} as const;

const GROUPS = { leg: 0.55, trunk: 0.35, arm: 0.5, breadth: 0.45, head: 0.3 };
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

/** One row per call, so each band's file:line is its own line (validate's findings point here). */
const rowsAt = (H: number) => (id: string, label: string, kind: SegmentBand["kind"], frac: number, sdMm: number, rho: number, group: string | undefined, source: string): SegmentBand =>
  ({ ...segmentRow(H, id, label, kind, frac, sdMm, rho, group, source), at: rowAt(2) });

/** The record's segment ids for a person (what body / skeleton generators read). */
export const HUMAN_SEGMENTS = ["stature", "ankleHeight", "shank", "kneeHeight", "thigh", "hipJointHeight", "crotchHeight", "sittingHeight", "seatToHip", "hipToAcromion", "acromionToCrown", "neck", "headHeight", "upperArm", "forearm", "hand", "armSpan", "foot", "biacromial", "hipBreadth", "waistBreadth", "buttockDepth"] as const;

const H_F = 1.6285, H_M = 1.7564, H_C6 = 1.155;
const F = rowsAt(H_F), M = rowsAt(H_M), C = rowsAt(H_C6);

export const HUMAN_FEMALE_ADULT: Population = {
  id: "human.female.adult", title: "Adult woman (ANSUR II female)", species: "human", sex: "female", age: "adult", years: [17, 58], size: "stature",
  groups: GROUPS, sources: HUMAN_SOURCES, links: LINKS(), ratios: RATIOS(),
  segments: [
    F("stature", "stature (barefoot)", "size", 1, 64.2, 1, undefined, "AN stature"),
    F("ankleHeight", "ankle joint height (lateral malleolus)", "height", .038, 5, .45, "leg", "AN lateral malleolus height"),
    F("shank", "shank (knee joint centre to ankle joint centre)", "length", .232, 15, .80, "leg", "AN tibiale height - lateral malleolus height, + knee joint-centre offset ([DC] .246)"),
    F("kneeHeight", "knee joint centre height", "height", .270, 17, .85, "leg", "AN tibiale height + ~1.3 cm joint-centre offset"),
    F("thigh", "thigh (hip joint to knee joint)", "length", .243, 17, .78, "leg", "AN trochanterion height - tibiale height ([DC] .245)"),
    F("hipJointHeight", "hip joint (trochanterion) height", "height", .513, 33, .90, "leg", "AN trochanterion height"),
    F("crotchHeight", "crotch height", "height", .455, 36, .85, "leg", "AN crotch height"),
    F("sittingHeight", "sitting height", "height", .523, 35, .80, "trunk", "AN sitting height"),
    F("seatToHip", "seat surface to hip joint (sitting)", "height", .036, 8, .30, "trunk", "AN sitting height - (stature - trochanterion height)"),
    F("hipToAcromion", "hip joint to acromion (vertical)", "length", .306, 22, .70, "trunk", "AN acromial height - trochanterion height"),
    F("acromionToCrown", "acromion to crown (vertical)", "length", .181, 11, .45, "head", "AN stature - acromial height"),
    F("neck", "acromion line to chin (vertical)", "length", .049, 8, .25, "head", "AN acromion-to-crown - head height"),
    F("headHeight", "head height (vertex to menton)", "length", .132, 8, .35, "head", "AN head length / [DC] .130"),
    F("upperArm", "upper arm (acromion to radiale)", "length", .192, 16, .80, "arm", "AN acromion-radiale length"),
    F("forearm", "forearm (radiale to stylion)", "length", .148, 13, .75, "arm", "AN radiale-stylion length"),
    F("hand", "hand length", "length", .1105, 9, .70, "arm", "AN hand length"),
    F("armSpan", "arm span, fingertip to fingertip", "length", 1.005, 45, .85, "arm", "AN span"),
    F("foot", "foot length", "length", .150, 12, .75, undefined, "AN foot length"),
    F("biacromial", "shoulder breadth (biacromial)", "breadth", .224, 18, .45, "breadth", "AN biacromial breadth"),
    F("hipBreadth", "hip breadth (standing)", "breadth", .226, 24, .40, "breadth", "AN hip breadth"),
    F("waistBreadth", "waist breadth", "breadth", .181, 30, .25, "breadth", "AN waist breadth"),
    F("buttockDepth", "buttock surface behind the hip joint (standing)", "depth", .072, 11, .20, "breadth", "AN buttock depth, halved"),
  ],
};

export const HUMAN_MALE_ADULT: Population = {
  id: "human.male.adult", title: "Adult man (ANSUR II male)", species: "human", sex: "male", age: "adult", years: [17, 58], size: "stature",
  groups: GROUPS, sources: HUMAN_SOURCES, links: LINKS(), ratios: RATIOS(),
  segments: [
    M("stature", "stature (barefoot)", "size", 1, 68.6, 1, undefined, "AN stature"),
    M("ankleHeight", "ankle joint height (lateral malleolus)", "height", .040, 5, .45, "leg", "AN lateral malleolus height"),
    M("shank", "shank (knee joint centre to ankle joint centre)", "length", .233, 16, .80, "leg", "AN tibiale height - lateral malleolus height, + knee joint-centre offset ([DC] .246)"),
    M("kneeHeight", "knee joint centre height", "height", .273, 18, .85, "leg", "AN tibiale height + ~1.3 cm joint-centre offset"),
    M("thigh", "thigh (hip joint to knee joint)", "length", .250, 18, .78, "leg", "AN trochanterion height - tibiale height ([DC] .245)"),
    M("hipJointHeight", "hip joint (trochanterion) height", "height", .523, 36, .90, "leg", "AN trochanterion height"),
    M("crotchHeight", "crotch height", "height", .473, 38, .85, "leg", "AN crotch height"),
    M("sittingHeight", "sitting height", "height", .522, 36, .80, "trunk", "AN sitting height"),
    M("seatToHip", "seat surface to hip joint (sitting)", "height", .045, 9, .30, "trunk", "AN sitting height - (stature - trochanterion height)"),
    M("hipToAcromion", "hip joint to acromion (vertical)", "length", .297, 22, .70, "trunk", "AN acromial height - trochanterion height"),
    M("acromionToCrown", "acromion to crown (vertical)", "length", .180, 11, .45, "head", "AN stature - acromial height"),
    M("neck", "acromion line to chin (vertical)", "length", .050, 9, .25, "head", "AN acromion-to-crown - head height"),
    M("headHeight", "head height (vertex to menton)", "length", .130, 8, .35, "head", "AN head length / [DC] .130"),
    M("upperArm", "upper arm (acromion to radiale)", "length", .194, 17, .80, "arm", "AN acromion-radiale length"),
    M("forearm", "forearm (radiale to stylion)", "length", .153, 14, .75, "arm", "AN radiale-stylion length"),
    M("hand", "hand length", "length", .1105, 9, .70, "arm", "AN hand length"),
    M("armSpan", "arm span, fingertip to fingertip", "length", 1.03, 48, .85, "arm", "AN span"),
    M("foot", "foot length", "length", .154, 13, .75, undefined, "AN foot length"),
    M("biacromial", "shoulder breadth (biacromial)", "breadth", .236, 19, .45, "breadth", "AN biacromial breadth"),
    M("hipBreadth", "hip breadth (standing)", "breadth", .196, 21, .50, "breadth", "AN hip breadth"),
    M("waistBreadth", "waist breadth", "breadth", .182, 30, .25, "breadth", "AN waist breadth"),
    M("buttockDepth", "buttock surface behind the hip joint (standing)", "depth", .0685, 11, .20, "breadth", "AN buttock depth, halved"),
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
