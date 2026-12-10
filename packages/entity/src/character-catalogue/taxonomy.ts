// The one category tree (CATALOGUE.md §2). Every primitive and recipe hangs off a node here. A node's description and
// features are what an AI model reads to classify a portrait; `pick` says whether a character picks a recipe there.
import type { Pack, TaxonomyNode } from "./types.ts";

const N = (id: string, title: string, owner: string, pick: TaxonomyNode["pick"], description: string, features: readonly string[] = [], extra: Partial<TaxonomyNode> = {}): TaxonomyNode => {
  const dot = id.lastIndexOf(".");
  return { id, parent: dot < 0 ? null : id.slice(0, dot), title, owner, pick, description, features, ...extra };
};

export const TAXONOMY_NODES: readonly TaxonomyNode[] = [
  // ---------------------------------------------------------------- body
  N("body", "Body", "anatomy", "none", "The whole figure: base archetype, build and proportions. All bases share one topology and skeleton."),
  N("body.base", "Base body", "anatomy", "one", "The base body archetype the person blends from: slim, athletic, curvy-soft, heavy, tall-lean, short-stocky, per frame.", ["overall silhouette", "shoulder-to-hip ratio", "how much soft mass", "height against the frame"]),
  N("body.build", "Build", "anatomy", "none", "Muscle, weight and soft-tissue fields on the chosen base (stature is the proportion record's size).", ["muscle definition", "body fat", "bust"]),
  N("body.proportion", "Proportion", "anatomy", "one", "The segment record (SYSTEM.md §8): the population's bands, the size driver (stature, withers height) and any segment drivers, solved by @keel-engine/entity/proportion. Every body and skeleton generator reads segment lengths only from it. Recipes here are driver presets in SD (long legs, broad shoulders); anything unset is derived from the bands through their correlations and links, never guessed.", ["height against the frame", "leg length vs torso", "crotch height", "shoulder breadth", "hip breadth", "arm length", "head size against the body"], { optional: true }),
  // ---------------------------------------------------------------- population (an axis: species / sex / age band)
  N("body.neck", "Neck", "face-variety", "one", "The neck's girth and surface on the saved neck: width and depth (fractions; ANSUR II neck circumference CV 5-6 %), laryngeal prominence, sternocleidomastoid ridge, trapezius slope and mass, platysma, age creases, submental fullness (character-face/neck.ts, neckOf). The neck's LENGTH is not here: it is body.proportion's neck segment.", ["neck thickness", "Adam's apple", "trapezius slope", "neck lines", "fullness under the chin"], { optional: true }),
  N("population", "Population", "anatomy", "one", "The species, sex and age band whose proportion bands the body is solved from (human adult female / male, child, cat adult / kitten). Each band row cites its survey. Content packs register populations; a portrait classifies this first, then stature.", ["species", "apparent sex", "apparent age (child, adult)", "stature against surroundings"], { optional: true }),
  // ---------------------------------------------------------------- face
  N("face", "Face", "face-variety", "none", "The existing head, deformed by bounded anthropometric fields (SD-scaled, Farkas / ANSUR II). Shape recipes give the start; the person's own fields are fitted.", ["face outline", "feature placement"]),
  N("face.archetype", "Face archetype", "face-variety", "one", "The overall face shape (oval, round, square, heart, long, diamond) and the population prior it is drawn around.", ["face outline from the front: widest at cheekbones, jaw or forehead", "length vs width", "jaw angle"], { optional: true }),
  N("face.shape", "Face proportions", "face-variety", "none", "Face width, the middle third's height, the forehead's slope.", ["bizygomatic width", "midface length", "forehead fullness"]),
  N("face.eyes", "Eyes (shape)", "face-variety", "one", "Eye size, spacing, height, canthal tilt, depth, lid crease, hooding, monolid.", ["eye size against the face", "distance between the eyes", "upward or downward tilt of the outer corner", "visible lid crease or none", "hooding"], { optional: true }),
  N("face.brows", "Brows (shape)", "face-variety", "one", "Brow height, arch, thickness and the brow ridge. Colour is look's (hair.colour).", ["brow height over the eye", "arch", "thick or thin", "brow ridge"], { optional: true }),
  N("face.lashes", "Lashes", "face-variety", "none", "Lash length, curl and density.", ["long or short lashes", "curl"]),
  N("face.nose", "Nose", "face-variety", "one", "Bridge height, width, dorsum profile, tip projection, rotation and width, alar width, nostril flare.", ["bridge height in profile", "hump or scoop", "tip up-turned or drooping", "nose width at the nostrils"], { optional: true }),
  N("face.cheeks", "Cheeks", "face-variety", "one", "Cheekbone height and prominence, buccal fullness, hollows.", ["high or low cheekbones", "full or hollow cheeks"], { optional: true }),
  N("face.lips", "Lips", "face-variety", "one", "Upper and lower lip height, mouth width, cupid's bow.", ["full or thin lips", "upper vs lower lip", "mouth width", "defined cupid's bow"], { optional: true }),
  N("face.jaw", "Jaw and chin", "face-variety", "one", "Jaw width, chin length, projection, width and cleft.", ["square or tapered jaw", "chin length", "chin forward or receding", "chin cleft"], { optional: true }),
  N("face.ears", "Ears", "face-variety", "none", "Ear size and protrusion.", ["ear size", "ears sticking out"]),
  N("face.age", "Age cues", "face-variety", "none", "Adult age and its cues: nasolabial folds, tear troughs.", ["apparent age", "smile lines", "under-eye hollows"]),
  // ---------------------------------------------------------------- skin
  N("skin", "Skin", "face-variety", "none", "Skin tone (melanin, haemoglobin, carotene, undertone) and marks."),
  N("skin.tone", "Skin tone", "face-variety", "one", "Tone on the Monk Skin Tone scale (1 lightest .. 10 deepest) with an undertone (cool, neutral, warm, olive).", ["skin lightness in neutral light", "undertone: pink, yellow, olive-green, neutral"], { optional: true }),
  N("skin.marks", "Skin marks", "face-variety", "many", "Freckles, moles and beauty marks, acne, scars, flush, vitiligo, age spots, pores, stubble shadow.", ["freckles over nose and cheeks", "a beauty mark and where", "scars", "redness", "patches of lighter skin"]),
  // tattoos (SYSTEM.md §10): a procedural skin-layer program; designs are generated from motif grammars, never copied
  N("skin.tattoo", "Tattoos", "tattoo", "many", "Tattoos on the skin layer (clothing covers them, they deform with the skin): style family (traditional, fine line, script, blackwork, tribal, geometric, floral, Japanese-style sleeve), body region, size fitted to the region's measured surface, ink age (blur, fade, blowout). Who has them and how many is drawn from population priors.", ["tattoos or not", "where (forearm, upper arm, sleeve, back, chest, ankle, neck, hand)", "style (bold outlines, fine line, lettering, solid black, colour)", "size against the region", "fresh or faded"], { priors: true }),
  // ---------------------------------------------------------------- hair (shape: hair engineer; colour: look)
  N("hair", "Hair", "hair", "none", "Scalp hair: the cut, lengths by region, texture, tie, bangs, part, loss (hair engineer); colour and dye (look).", ["overall hairstyle"]),
  N("hair.style", "Named hairstyle", "hair", "one", "A named style composed from cut, texture, tie, bangs and part recipes (over-shoulder ponytail, skin fade...). Optional: a character may pick the parts instead.", ["the hairstyle as a stylist would name it"], { optional: true }),
  N("hair.cut", "Cut", "hair", "one", "The style family: long, mid, lob, bob, shag, pixie, crop, quiff, slick-back, undercut, buzz, fade, afro, bald.", ["length at the back: below shoulders, at the shoulders, chin, short, scalp", "short sides", "volume shape"]),
  N("hair.length", "Lengths", "hair", "none", "Straightened length by region (top, front, sides, back), in metres.", ["where the ends fall: collarbone, chest, mid-back"]),
  N("hair.texture", "Texture", "hair", "one", "Straight, wavy, curly or coily, with a real curl radius and pitch.", ["straight, S-waves, ringlets, tight coils", "frizz"]),
  N("hair.tie", "Tie", "hair", "one", "Hair gathered: ponytail (mid, high, low), bun, top knot, braid, or loose.", ["hair gathered and where", "a tail behind the head", "a bun"]),
  N("hair.bangs", "Bangs", "hair", "one", "Fringe: none, blunt, curtain, side-swept, wispy.", ["hair over the forehead", "fringe shape"]),
  N("hair.part", "Part", "hair", "one", "Parting: centre, left, right, none.", ["visible parting line and its side"]),
  N("hair.tuck", "Tuck", "hair", "one", "Where the hair lies in the clothing stack (the contact grammar, entity/contact parseTuck): over the outermost layer; tucked into the back collar; inside an open outer layer; one side inside. Every option has a validity rule against the outfit's openings and is drawn by a seed only after its look gate (>= 7).", ["hair over the jacket", "hair tucked into the collar", "hair inside an open jacket", "one side inside, one outside"], { optional: true }),
  N("hair.drape", "Drape", "hair", "one", "Where long lengths fall at rest: down the back, or forward over one shoulder (colliding with the outer shell). A groom option, not a layer tuck.", ["hair forward over the left or right shoulder", "all down the back"], { optional: true }),
  N("hair.loss", "Hair loss", "hair", "none", "Recession (temples then crown) and diffuse thinning.", ["receding temples", "thin crown", "bald top"]),
  N("hair.colour", "Hair colour", "look-variety", "one", "Natural scalp-hair colour from melanin (eumelanin / pheomelanin), greying and sun lightening. Brows, hairline and beard follow it.", ["hue and depth of the hair in neutral light", "grey share", "sun-lightened lengths"], { spread: true }),
  N("hair.dye", "Dye placement", "look-variety", "one", "Where a dye sits: full, balayage, highlights, ombre, money pieces, streaks, two-tone, peekaboo, tips.", ["colour that differs from the roots", "where it sits: face-framing, ends, streaks, all over"], { optional: true }),
  N("hair.dye-colour", "Dye colour", "look-variety", "one", "The dye's colour: unnatural (pink, teal, violet...) or a natural shade.", ["the dyed sections' colour"], { optional: true }),
  // ---------------------------------------------------------------- facial hair
  N("facial-hair", "Facial hair", "hair", "none", "Beard and moustache: the program (hair engineer) and its colour (look)."),
  N("facial-hair.style", "Beard style", "hair", "one", "The facial-hair program: none, stubble, shadow, moustache, chevron, handlebar, horseshoe, goatee, van dyke, anchor, chin strap, short boxed, full, long, mutton chops.", ["hair on chin, cheeks, upper lip", "length", "neckline and cheek line"], { optional: true }),
  N("facial-hair.colour", "Beard colour", "look-variety", "one", "The beard against the scalp hair: match, darker, grey-salted, dyed.", ["beard darker, greyer or the same as the hair"], { optional: true }),
  // ---------------------------------------------------------------- look
  N("look", "Look", "look-variety", "none", "Eyes, nails, polish and make-up: material-only fields (uniforms), never geometry except nail plates."),
  N("look.eyes", "Eye colour", "look-variety", "one", "Iris colour from stroma melanin, lipochrome and scatter; central and sectoral heterochromia; contacts.", ["iris colour", "a ring of another colour round the pupil", "two different eyes"]),
  N("look.nails", "Nails", "look-variety", "one", "Nail plate shape (round, oval, almond, squoval, square, coffin, stiletto) and free-edge length.", ["nail shape", "nail length past the fingertip"]),
  N("look.polish", "Polish", "look-variety", "one", "One polish for fingers (and toes by default): none, clear, cream, metallic, chrome, glitter, french; colour, gloss, chip.", ["polish colour and finish", "french tips", "chipped"]),
  N("look.makeup", "Make-up", "look-variety", "one", "Lip colour and gloss, liner, lid shadow.", ["lip colour", "eyeliner", "eyeshadow colour"]),
  // ---------------------------------------------------------------- wardrobe
  N("wardrobe", "Wardrobe", "wardrobe", "none", "Pattern-cut garments draped on the body, in layers. (Spike paused: recipes are drafts.)"),
  N("wardrobe.outfit", "Outfit", "wardrobe", "one", "A named outfit composed of garment recipes by layer.", ["the outfit as a stylist would name it"], { optional: true }),
  N("wardrobe.top", "Top", "wardrobe", "one", "The base top layer: tee, tank, shirt, knit.", ["neckline", "sleeve length", "fit"], { optional: true }),
  N("wardrobe.outer", "Outer", "wardrobe", "one", "Jacket or coat over the top: bomber, denim, leather, coat.", ["jacket type", "length", "closure"], { optional: true }),
  N("wardrobe.bottom", "Bottom", "wardrobe", "one", "Trousers, jeans, skirt, shorts.", ["leg shape", "length", "rise"], { optional: true }),
  // ---------------------------------------------------------------- footwear
  N("footwear", "Footwear", "footwear", "none", "Last-based shoes on the anatomy foot: a program, its colourway and material, and its fit."),
  N("footwear.family", "Shoe family (pool)", "footwear", "one", "A character's seeded shoe pool (SYSTEM.md 9.y): the family drawn by seed weight (normal platform, pink platform, platform sandal, pink tennies for Her); within a family the footwear generator varies sole height (4-8 cm front, heel and pitch to match), sole style, upper and closure, tint and material. Sandals need the bare-foot layer and drive the hem state (9.x).", ["platform shoe or sandal or sneaker", "pink or neutral", "sole height", "bare toes"], { optional: true }),
  N("footwear.program", "Shoe", "footwear", "one", "The shoe program: sneaker, hightop, runner, slipon, chelsea, combat, blockboot, loafer, driver; open: mule, slide, flipflop, strappy, gladiator, platform.", ["closed or open shoe", "shaft height", "heel height", "laces", "sole type"]),
  N("footwear.colourway", "Colourway", "footwear", "one", "The program's palette: upper, overlays, sole, laces, lining.", ["upper colour", "sole colour", "contrast panels"]),
  N("footwear.material", "Upper material", "footwear", "one", "Leather, suede, canvas, rubber or patent (uniforms only).", ["shine", "nap", "canvas weave"]),
  N("footwear.fit", "Shoe geometry", "footwear", "none", "Heel and forefoot stack, shaft height, toe spring and shape, eyelets.", ["heel height", "toe shape"]),
  // ---------------------------------------------------------------- accessories
  N("accessories", "Accessories", "look-variety", "none", "Eyewear, headwear, jewellery: worn over the character's own body and hair."),
  N("accessories.eyewear", "Eyewear", "look-variety", "one", "Glasses or sunglasses: shape, frame finish, lens, size, fitted to the face.", ["glasses or not", "frame shape", "frame colour", "tinted or mirrored lenses"], { optional: true }),
  N("accessories.headwear", "Headwear", "look-variety", "one", "Cap, beanie, fez or none (the hair engineer compresses the groom under it); a fitted hat's crown, perch and diameter.", ["a hat and its kind", "how high and far back it sits"], { optional: true }),
  N("accessories.prop", "Held prop", "look-variety", "one", "A signature prop carried in one hand (a bread knife, a cleaver): the KEEL held-prop registry's entry and its grip.", ["something held in the hand", "how it is gripped"], { optional: true }),
  // jewellery (SYSTEM.md §10): one family of generative accessory programs; named variants are ranges of one primitive
  // (a hoop is a diameter range); where an item rests is simulated against the outer shell, never authored
  N("accessories.jewellery", "Jewellery", "jewellery", "none", "Earrings, piercings, necklaces, bracelets, rings and watches: generative programs of size, gauge, metal, stones and mass, resting on the outer shell (accessory over outer).", ["earrings", "piercings", "necklace", "bracelets", "rings", "a watch"]),
  N("accessories.jewellery.earrings", "Earrings", "jewellery", "many", "Earrings in pierced lobes or cartilage: studs, hoops (a diameter range), huggies, drops, climbers; metal, stones, size, mass (drops swing).", ["earrings or not", "stud, hoop or drop", "size against the ear", "metal colour", "one ear or both"], { priors: true }),
  N("accessories.jewellery.piercings", "Piercings", "jewellery", "many", "Body and facial piercings other than lobe earrings: nostril, septum, eyebrow, lip, tongue, navel, industrial; gauge, ring or stud.", ["nose ring or stud", "septum ring", "eyebrow or lip piercing", "gauge (stretched lobes)"], { priors: true }),
  N("accessories.jewellery.necklace", "Necklace", "jewellery", "many", "Chains and pendants: length class (choker to opera), link, gauge, pendant; hangs on the outer shell.", ["necklace or not", "length (choker, collarbone, chest)", "chain or cord", "pendant"], { priors: true, coOwners: ["look-variety"] }),
  N("accessories.jewellery.necklace.layer", "Necklace layer", "jewellery", "one", "Where the necklace lies in the clothing stack (SYSTEM.md §10.3): under:<layer> (skin, chain, then the layer) or over:<layer> (resting on its outer shell); the hair.tuck grammar. Legal states come from the neckline, the outer closure and length against neckline depth (a choker is always on the skin); the design and the style cluster tilt the seed softly. Drawn by a seed only after its look gate (>= 7).", ["necklace under the shirt", "necklace over the shirt", "necklace inside the jacket", "necklace over the jacket"], { optional: true, priors: true, coOwners: ["look-variety"] }),
  N("accessories.jewellery.bracelet", "Bracelets", "jewellery", "many", "Bangles, chains, cuffs and cords on the wrist; fitted to the wrist circumference from body.proportion.", ["bracelets or not", "bangle, chain, cuff or cord", "which wrist", "how many"], { priors: true }),
  N("accessories.jewellery.ring", "Rings", "jewellery", "many", "Rings by finger: band, signet, solitaire, stacked; width, metal, stone.", ["rings or not", "which fingers", "band, signet or stone", "metal colour"], { priors: true }),
  N("accessories.jewellery.watch", "Watch", "jewellery", "one", "A wristwatch: case diameter and lug range, dial, strap (fitted to the wrist circumference), under or over the sleeve per the clothing stack.", ["a watch or not", "which wrist", "case size", "metal, leather or rubber strap", "dial colour"], { optional: true, priors: true }),
  // ---------------------------------------------------------------- performance
  N("performance", "Performance", "idle", "none", "How the character moves: idle personality, gait."),
  N("performance.idle", "Idle personality", "idle", "one", "Seeded idle personality: how restless, curious, fidgety, how quickly they tire.", ["calm or restless", "fidgety"], { optional: true }),
  N("performance.gait", "Gait", "gait", "one", "Walk style (planned).", ["stride", "arm swing"], { optional: true }),
  N("performance.expression", "Held expression", "idle", "none", "The face a character holds at rest or in its mint pose: brows up, eyes wide, mouth open, a smile or a one-sided smirk.", ["raised brows", "wide eyes", "a half smile"]),
  N("performance.signature", "Signature idles", "idle", "many", "Idles a character is known for, with weights over the shared idle library (a knife flourish, a hat adjust, a hand wipe, a shrug).", ["a habitual gesture"]),
  // ---------------------------------------------------------------- presentation (the mint art's staging, not the person)
  N("presentation", "Presentation", "presentation", "none", "How the character is staged for its mint art: pose, scene, camera, light and head angle."),
];

/** The taxonomy as a pack (the registry starts from it; generator packs add primitives and recipes to its nodes). */
export const TAXONOMY: Pack = { id: "taxonomy", owner: "recipe-architect", version: "1.0.0", description: "keel.character@1 catalogue taxonomy v1 (CATALOGUE.md §2)", nodes: TAXONOMY_NODES };
