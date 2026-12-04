import assert from "node:assert/strict";
import { test } from "node:test";
import { bindMotionPoint, sampleClipTracks, sequenceClips, type MotionTrack } from "../src/authored-motion.ts";

test("an authored sequence seeks and blends in absolute time and crosses skipped clips", () => {
  const sequence = sequenceClips([
    { duration: 1, sample: u => u, events: [{ at: .5, cue: "start" }, { at: 1, cue: "first end" }] },
    { duration: 1, sample: u => 3 + u, blendIn: .5, events: [{ at: 0, cue: "second start" }, { at: .25, cue: "skipped" }] },
    { duration: 1, sample: u => 5 + u, direction: "reverse", events: [{ at: .5, cue: "reverse is silent" }] },
    { duration: 1, sample: u => 5 + u, ease: "smooth", events: [{ at: .5, cue: "end" }] },
  ], (from, to, amount) => from + (to - from) * amount);

  assert.equal(sequence.sample(1), 1);
  assert.equal(sequence.sample(1.25), 2.125);
  assert.equal(sequence.sample(2.4), 5.6);
  assert.equal(sequence.sample(1.25), 2.125);
  assert.deepEqual(sequence.cuesBetween(.7, 2.8), ["first end", "second start", "skipped"]);
  assert.deepEqual(sequence.cuesBetween(2.8, .7), []);
  assert.deepEqual(sequence.cuesBetween(2.8, 2.8), []);
  assert.deepEqual(sequence.cuesBetween(3.49, 3.51), ["end"]);
});

test("a named pin resolves live local offsets after its moving anchor and fails closed when absent", () => {
  type Role = "hand" | "handle";
  const keys = [{ at: 0, value: [0, 0, 0] }, { at: 1, value: [0, 1, 0] }] as const;
  const tracks: MotionTrack<Role>[] = [
    { target: "hand", channel: "position", space: "handle", keys },
    { target: "handle", channel: "position", keys },
  ];
  const frame = sampleClipTracks(tracks, .5);
  assert.deepEqual(frame.tracks.map(track => track.target), ["handle", "hand"]);
  assert.deepEqual(sampleClipTracks(tracks, .5, id => id !== "handle"), { tracks: [], skipped: ["handle"] });
  let hinge = 2;
  const anchors = { handle: ([x, y, z]: readonly [number, number, number]) => [x, y, z + hinge] as const };
  assert.deepEqual(bindMotionPoint(frame.tracks[1], anchors, [.1, .05, .2]), [.1, .55, 2.2]);
  hinge = 4;
  assert.deepEqual(bindMotionPoint(frame.tracks[1], anchors), [0, .5, 4]);
  assert.equal(bindMotionPoint(frame.tracks[1], {}), undefined);
});
