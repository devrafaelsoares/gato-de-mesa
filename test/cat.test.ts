import assert from "node:assert/strict";
import { test } from "node:test";
import { CatBrain, GROOM_MS, withinPawReach } from "../src/domain/cat";

test("the cat never pounces at the pointer in front of its own face", () => {
  assert.equal(withinPawReach({ x: 100, y: 70 }), false);
  assert.equal(withinPawReach({ x: 60, y: 95 }), false);
  // beside the head or over the desk, within a paw's reach
  assert.equal(withinPawReach({ x: 168, y: 80 }), true);
  assert.equal(withinPawReach({ x: 40, y: 150 }), true);
  // too far, or under the desk
  assert.equal(withinPawReach({ x: 260, y: 100 }), false);
  assert.equal(withinPawReach({ x: 100, y: 215 }), false);
});

test("now and then, while it is quiet, the cat licks a paw; any input stops it", () => {
  let t = 0;
  const brain = new CatBrain(() => t, () => 0.5);
  // random() = .5: the first grooming is due at 15 s + 22.5 s
  t = 37_000;
  brain.handle({ type: "key", code: 30, label: "a", down: true });
  brain.handle({ type: "key", code: 30, label: "a", down: false });
  // busy typing: it waits for a quiet moment instead
  t = 38_000;
  assert.equal(brain.pose(false).grooming, null);
  t = 43_500;
  assert.equal(brain.pose(false).grooming, "right");
  assert.equal(brain.pose(false).eyes, "happy");
  t = 44_000;
  assert.equal(brain.pose(true).grooming, null, "never with privacy on");
  brain.handle({ type: "wheel", direction: 1 });
  assert.equal(brain.pose(false).grooming, null);
});

test("a grooming lasts a few seconds and the next one comes much later", () => {
  let t = 0;
  const brain = new CatBrain(() => t, () => 0.5);
  t = 37_500;
  // quiet since 0: 37.5 s idle is already drowsy, so no grooming that late
  assert.equal(brain.pose(false).grooming, null);
  brain.handle({ type: "wheel", direction: 1 });
  t = 37_500 + 5000 + 1000; // the retry, 5 s later, with 6 s idle
  assert.equal(brain.pose(false).grooming, "right");
  t += GROOM_MS + 1;
  assert.equal(brain.pose(false).grooming, null);
});

test("a pointer the cat notices but cannot reach leaves the paw on the mouse", () => {
  let t = 1000;
  const brain = new CatBrain(() => t, () => 0.5);
  // darting fast just beyond the paws' reach, beside the cat
  for (let i = 0; i < 12; i++) {
    t += 40;
    const x = i % 2 ? 228 : 236;
    brain.handle({ type: "gaze", x: 0.9, y: 0, at: { x, y: 120 } });
  }
  const pose = brain.pose(false);
  assert.equal(pose.right, "mouse", "the paw keeps the mouse");
  assert.equal(pose.hunt, null, "no leap at what it can't get");
});

test("prey within reach does take the paw off the mouse", () => {
  let t = 1000;
  const brain = new CatBrain(() => t, () => 0.5);
  brain.handle({ type: "gaze", x: 0.9, y: 0, at: { x: 260, y: 140 } });
  for (let i = 0; i < 12; i++) {
    t += 40;
    const x = i % 2 ? 150 : 165;
    brain.handle({ type: "gaze", x: 0.5, y: 0.2, at: { x, y: 150 } });
  }
  assert.notEqual(brain.pose(false).right, "mouse");
});
