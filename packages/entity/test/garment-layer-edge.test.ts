import assert from "node:assert/strict";
import { test } from "node:test";
import { layerEdgeRadius, type LayerEdgeFit } from "../src/garment/layer-edge.ts";

const jersey: LayerEdgeFit = {
  layer: "jersey", against: "denim", zone: "waistband",
  over: { clearance: .02, edgeClearance: .01, edgeBlend: [-.08, -.02], release: [.008, .055] },
  under: { clearance: .004, release: [.002, .015] },
};

test("an outer garment clears the posed layer by its selected edge fit", () => {
  assert.equal(layerEdgeRadius(jersey, "over", .08, .14, -.1), .15000000000000002);
  assert.equal(layerEdgeRadius(jersey, "over", .08, .14, -.01), .16);
  assert.equal(layerEdgeRadius(jersey, "over", .17, .14, -.01), .17);
  assert.equal(layerEdgeRadius(jersey, "over", .08, .14, .06), .08);
  assert.ok(layerEdgeRadius(jersey, "over", .08, .14, .03) < .16);
});

test("an under layer clears the inside of the same posed boundary", () => {
  assert.equal(layerEdgeRadius(jersey, "under", .18, .14, -.01), .136);
  assert.equal(layerEdgeRadius(jersey, "under", .18, .14, .025), .18);
});
