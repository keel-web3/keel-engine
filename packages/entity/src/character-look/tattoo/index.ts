// [tattoo] keel.character@1 look.tattoos: a procedural skin-layer program (SKYWAY SYSTEM.md §10). Motif grammars per style
// family, body charts sized from §8, population priors, a deterministic aged ink atlas with SCREEN_TIERS forms, and
// diagnose rules.
export { STYLES, MOTIFS, STYLE_BANDS, designOf, designBounds, isWrap, type TattooStyle, type DesignSpec, type Design } from "./design.ts";
export { SCRIPT_WORDS, SCRIPT_PAIRS, scriptWord } from "./script.ts";
export { INKS, INK_NAMES, INK_DENSITY, PALETTES, PALETTE_NAMES, inkAge, agedInk, type InkName, type PaletteName, type InkAge } from "./ink.ts";
export { CIRCUMFERENCES, PROFILE_NOTE, REGIONS, REGION_IDS, acrossAt, chartOf, mergeCharts, measuresOf, proportionCharts, regionExtent, regionOf, type BodyMeasures, type Chart, type ChartId, type ChartKind, type Crease, type Region, type RegionId, type Side } from "./regions.ts";
export * from "./priors.ts";
export { chartSideOf, decodeTattoos, encodeTattoos, footprint, footprintOverlap, placePiece, seedTattoos, tattooStages, tattoosOf, type TattooContext, type TattooPiece, type TattooPins, type TattooSet } from "./place.ts";
export { ATLAS_DESKTOP, ATLAS_PHONE, atlasKey, cachedAtlas, inkAtlas, inkTile, pieceDesign, type AtlasOpts, type AtlasRect, type InkAtlas, type InkTile } from "./raster.ts";
export * from "./diagnose.ts";
export { tattooPack, tattooSectionOf, TATTOO_ENUMS } from "./pack.ts";
