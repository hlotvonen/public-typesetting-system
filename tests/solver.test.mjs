// Solver tests. Run with: node tests/solver.test.mjs

import { test } from "node:test";
import assert from "node:assert/strict";
import { DROPPED_PENALTY, RAG_ROOM, findExpansions, solve } from "../src/solver.js";

// A line from a pattern: each letter is 10 wide, each space 5.
function line(pattern, x0 = 0, x1 = 100) {
  const items = [...pattern].map((c) => ({ kind: "glyph", isSpace: c === " ", width: c === " " ? 5 : 10, x: 0 }));
  let last = items.length - 1;
  while (last >= 0 && items[last].isSpace) last--;
  const naturalWidth = items.slice(0, last + 1).reduce((sum, item) => sum + item.width, 0);
  return { items, expansions: findExpansions(items), span: { x0, x1 }, naturalWidth };
}

function glue(l, { shrink = 0, stretch = 0 } = {}) {
  for (const e of l.expansions) {
    e.shrink = shrink === Infinity ? Infinity : e.natural * shrink;
    e.stretch = stretch === Infinity ? Infinity : e.natural * stretch;
  }
  return l;
}

const start = (x, more = {}) => ({ at: "start", x, ...more });
const end = (x, more = {}) => ({ at: "end", x, ...more });
const expansionPin = (expansion, x, more = {}) => ({ at: "expansion", expansion, x, ...more });
const itemPin = (item, x, more = {}) => ({ at: "item", item, x, ...more });

const near = (actual, expected, message) =>
  assert.ok(Math.abs(actual - expected) < 1e-6, `${message ?? ""} ${actual} ≠ ${expected}`);
const nearAll = (actual, expected) => expected.forEach((e, k) => near(actual[k], e, `[${k}]`));

test("no pins: natural spacing from the span start", () => {
  const s = solve(line("ab cd", 20, 100), []);
  assert.equal(s.feasible, true);
  nearAll(s.xs, [20, 30, 40, 45, 55]);
  assert.deepEqual(s.kept, []);
});

test("start and end pins justify the line", () => {
  // Natural 45 in a span of 100: the one expansion grows from 5 to 60.
  const s = solve(glue(line("ab cd"), { stretch: Infinity }), [[start(0), end(100)]]);
  assert.equal(s.feasible, true);
  nearAll(s.xs, [0, 10, 20, 80, 90]);
  assert.equal(s.kept.length, 2);
  near(s.ratios[0], 12);
});

test("a preferred group that can't be met is dropped whole", () => {
  // Stretch to 2× natural isn't enough to fill 100.
  const s = solve(glue(line("ab cd"), { stretch: 1 }), [[start(0), end(100)]]);
  assert.equal(s.feasible, true);
  assert.deepEqual(s.kept, []);
  assert.deepEqual(s.dropped.map((p) => p.id), ["start", "end"]);
  nearAll(s.xs, [0, 10, 20, 25, 35]);
});

test("dropping a group costs a million, or the highest of its pins' dropCost", () => {
  const dropped = (pins) => solve(glue(line("ab cd"), { stretch: 1 }), [pins]).cost.dropped;
  near(dropped([start(0), end(100)]), DROPPED_PENALTY);
  near(dropped([{ ...start(0), dropCost: 0 }, { ...end(100), dropCost: 50 }]), 50);
  near(dropped([{ ...start(0), dropCost: 0 }, { ...end(100), dropCost: 0 }]), 0);
});

test("a pin's limit sets how far its spaces overstretch, its dropCost what giving up costs", () => {
  // The space (5, stretching 5) overstretched to 60: badness 100 · 11³.
  const soft = () => {
    const l = glue(line("ab cd"), { stretch: 1 });
    for (const e of l.expansions) e.overstretch = true;
    return l;
  };
  const pinned = (more) => solve(soft(), [[start(0, more), end(100, more)]]);
  near(pinned({}).cost.glue, 100 * 11 ** 3); // within a million
  const sooner = pinned({ limit: 1e5 });
  assert.deepEqual(sooner.kept, []);
  near(sooner.cost.dropped, DROPPED_PENALTY); // giving up sooner costs as much
  // Kept past its dropCost, the line costs no more than its dropCost.
  const later = pinned({ limit: 1e7, dropCost: 1e5 });
  assert.equal(later.kept.length, 2);
  near(later.cost.glue, 1e5);
});

test("two groups pinning the same point keep it once", () => {
  const s = solve(glue(line("ab cd"), { stretch: Infinity }), [[start(0), end(100)], [start(0)]]);
  assert.equal(s.kept.length, 2);
  assert.deepEqual(s.dropped, []);
});

test("a later group that conflicts with an earlier one is dropped", () => {
  const s = solve(glue(line("ab cd"), { stretch: Infinity }), [[start(0), end(100)], [end(90)]]);
  assert.deepEqual(s.kept.map((p) => p.id), ["start", "end"]);
  assert.deepEqual(s.dropped.map((p) => p.id), ["end"]);
});

test("required pins decide feasibility", () => {
  // Expansion 0 centered at 50: "ab" (20) left of it fits, natural spacing.
  const fits = solve(line("ab cd"), [[expansionPin(0, 50, { required: true })]]);
  assert.equal(fits.feasible, true);
  nearAll(fits.xs, [27.5, 37.5, 47.5, 52.5, 62.5]);
  // At x 10 the left half (20 + 2.5) sticks out of the span.
  const fails = solve(line("ab cd"), [[expansionPin(0, 10, { required: true })]]);
  assert.equal(fails.feasible, false);
});

test("a required item pin places the item's center", () => {
  const s = solve(line("ab cd"), [[itemPin(3, 50, { required: true })]]);
  assert.equal(s.feasible, true);
  near(s.xs[3] + 5, 50);
});

test("with infinite stretch, only infinite expansions stretch", () => {
  const l = line("ab cd ef");
  l.expansions[0].stretch = Infinity;
  l.expansions[1].stretch = 100;
  const s = solve(l, [[start(0), end(100)]]);
  // Natural 70, so expansion 0 takes all 30.
  nearAll(s.xs, [0, 10, 20, 55, 65, 75, 80, 90]);
});

test("an overflowing line is fully shrunk and infeasible", () => {
  // Natural 80 in a span of 50; spaces may shrink by half, to 75.
  const s = solve(glue(line("abc de fg", 0, 50), { shrink: 0.5 }), []);
  assert.equal(s.feasible, false);
  nearAll(s.xs, [0, 10, 20, 30, 32.5, 42.5, 52.5, 55, 65]);
});

test("a line that fits by shrinking is shrunk only as much as needed", () => {
  // Natural 80 in a span of 72: 8 of the 10 shrinkable points are used.
  const s = solve(glue(line("abc de fg", 0, 72), { shrink: 1 }), []);
  assert.equal(s.feasible, true);
  near(s.xs[8] + 10, 72);
});

test("align places a line no pin holds", () => {
  const centered = line("ab cd");
  centered.align = 0.5;
  near(solve(centered, []).xs[0], (100 - 45) / 2);
  const right = line("ab cd", 20, 100);
  right.align = 1;
  near(solve(right, []).xs[4] + 10, 100);
  // Pins win over align.
  const pinned = glue(line("ab cd"), { stretch: Infinity });
  pinned.align = 0.5;
  near(solve(pinned, [[start(0), end(100)]]).xs[0], 0);
});

test("align doesn't move an overflowing line off the span start", () => {
  const l = line("abc de fg", 0, 50);
  l.align = 1;
  near(solve(l, []).xs[0], 0);
});

test("pins out of order are infeasible", () => {
  const s = solve(glue(line("ab cd"), { stretch: Infinity, shrink: 1 }),
    [[start(60, { required: true }), end(40, { required: true })]]);
  assert.equal(s.feasible, false);
});

test("an expansion without items (letterspacing) stretches between two letters", () => {
  const l = line("ab");
  l.expansions.push({ after: 0, count: 0, kind: "letter", natural: 0, shrink: 0, stretch: Infinity });
  const s = solve(l, [[start(0), end(100)]]);
  assert.equal(s.feasible, true);
  nearAll(s.xs, [0, 90]);
});

test("a pin on a zero-width expansion lands between its letters", () => {
  const l = line("abcd");
  l.expansions.push({ after: 1, count: 0, kind: "letter", natural: 0, shrink: 0, stretch: 0 });
  const s = solve(l, [[{ at: "expansion", expansion: 0, x: 50, required: true }]]);
  nearAll(s.xs, [30, 40, 50, 60]);
});

// Demerits growing as the square of the room: (10 + cost)² = 100 (1 + (room / RAG_ROOM)²).
const raggedCost = (unused) => 10 * Math.sqrt(1 + (unused / RAG_ROOM) ** 2) - 10;

test("cost: a ragged line costs by the room it leaves, except the last line", () => {
  // Natural 90 in 100: 10 unused.
  near(solve(line("abc def gh"), []).cost.total, raggedCost(10, 100));
  // Natural 45 in 100: 55 unused, in points, not a share of the measure.
  near(solve(line("ab cd"), []).cost.total, raggedCost(55, 100));
  near(solve(line("ab cd"), [], { isLastLine: true }).cost.total, 0);
});

test("cost: room a ragged line leaves past line.ragZone costs more, steeply", () => {
  // Natural 90 in 100: 10 unused. Within a zone of 20 it costs as usual;
  // past a zone of 8 by 2, a quarter of the zone; past a zone of 1 by 9, not
  // capped, so it costs more than past a zone of 2 by 8; past a zone of 0, 10000 more.
  near(solve({ ...line("abc def gh"), ragZone: 20 }, []).cost.total, raggedCost(10, 100));
  near(solve({ ...line("abc def gh"), ragZone: 8 }, []).cost.total, raggedCost(10, 100) + 100 * (2 / 8) ** 3);
  near(solve({ ...line("abc def gh"), ragZone: 1 }, []).cost.total, raggedCost(10, 100) + 100 * 9 ** 3);
  near(solve({ ...line("abc def gh"), ragZone: 2 }, []).cost.total, raggedCost(10, 100) + 100 * 4 ** 3);
  near(solve({ ...line("abc def gh"), ragZone: 0 }, []).cost.total, 2 * raggedCost(10, 100) + 10000);
  near(solve({ ...line("abc def gh"), ragZone: 2 }, [], { isLastLine: true }).cost.total, 0);
  // Unless line.ragLastLine: then a last line costs as the others.
  near(solve({ ...line("abc def gh"), ragZone: 2, ragLastLine: true }, [], { isLastLine: true }).cost.total, raggedCost(10, 100) + 100 * 4 ** 3);
});

test("cost: line.ragTarget measures the usual ragged cost from the room it asks for", () => {
  // Natural 90 in 100: 10 unused. A target of 10 costs nothing; one of 30
  // costs as 20 unused; within a zone of 36, 20 off the target costs 100 at
  // the 6 between them, past it the steep part is still from the zone.
  near(solve({ ...line("abc def gh"), ragTarget: 10 }, []).cost.total, 0);
  near(solve({ ...line("abc def gh"), ragTarget: 30 }, []).cost.total, raggedCost(20, 100));
  near(solve({ ...line("abc def gh"), ragZone: 36, ragTarget: 30 }, []).cost.total, 100 * (20 / 6) ** 3);
  near(solve({ ...line("abc def gh"), ragZone: 36, ragTarget: 14 }, []).cost.total, 100 * (4 / 22) ** 3);
  near(solve({ ...line("ab cd"), ragZone: 50, ragTarget: 15 }, []).cost.total, 100 * (40 / 35) ** 3 + 100 * (5 / 50) ** 3);
});

test("cost: shrinking costs its badness", () => {
  // 8 of 10 shrinkable points used: ratio 0.8.
  const s = solve(glue(line("abc de fg", 0, 72), { shrink: 1 }), []);
  near(s.cost.glue, 100 * 0.8 ** 3);
  near(s.cost.ragged, 0);
});

test("cost: infinite stretch is measured against natural width", () => {
  // Natural 70 in 80: the two spaces (10) grow by 10, ratio 1.
  const s = solve(glue(line("ab cd ef", 0, 80), { stretch: Infinity }), [[start(0), end(80)]]);
  near(s.cost.total, 100);
  // Very loose lines aren't capped, so they can still be told apart: the
  // one space grows by 55, 11 times its width.
  const loose = solve(glue(line("ab cd"), { stretch: Infinity }), [[start(0), end(100)]]);
  near(loose.cost.total, 100 * 11 ** 3);
});

test("cost: a dropped group adds a penalty", () => {
  const s = solve(glue(line("ab cd"), { stretch: 1 }), [[start(0), end(100)]]);
  near(s.cost.dropped, DROPPED_PENALTY);
  near(s.cost.total, DROPPED_PENALTY + raggedCost(55, 100));
});

test("cost: a pinned axis counts the unused width on both sides", () => {
  // "ab" and "cd" (20 each) around a space pinned at 50: 27.5 free on each side.
  const s = solve(line("ab cd"), [[expansionPin(0, 50, { required: true })]]);
  near(s.cost.ragged, raggedCost(55, 100));
});

test("overstretch: TeX's glue stretches past its stretch, at a badness over 100", () => {
  // Natural 70 in 100; each space stretches 5, but the line needs 30.
  const hard = solve(glue(line("ab cd ef"), { stretch: 1 }), [[start(0), end(100)]]);
  assert.deepEqual(hard.kept, []);
  const l = glue(line("ab cd ef"), { stretch: 1 });
  for (const e of l.expansions) e.overstretch = true;
  const soft = solve(l, [[start(0), end(100)]]);
  assert.equal(soft.kept.length, 2);
  nearAll(soft.xs, [0, 10, 20, 40, 50, 60, 80, 90]);
  near(soft.cost.glue, 100 * 3 ** 3);
});

test("overstretch: hard expansions take their full stretch, soft ones the rest", () => {
  const l = glue(line("ab cd ef"), { stretch: 1 });
  l.expansions[0].overstretch = true;
  const s = solve(l, [[start(0), end(100)]]);
  // Expansion 1 grows by its 5, expansion 0 by the other 25.
  nearAll(s.xs, [0, 10, 20, 50, 60, 70, 80, 90]);
});

test("fitness classes follow TeX: tight, decent, loose, very loose", () => {
  const justified = (x1, options) => solve(glue(line("ab cd ef", 0, x1), options), [[start(0), end(x1)]]);
  // Shrink 8 of 10: badness 51, tight.
  assert.equal(justified(62, { shrink: 1 }).fitness, 0);
  assert.equal(solve(line("ab cd"), []).fitness, 1);
  // Stretch 8 of 10: loose. Past its stretch: very loose.
  assert.equal(justified(78, { stretch: 1 }).fitness, 2);
  const l = glue(line("ab cd ef", 0, 90), { stretch: 1 });
  for (const e of l.expansions) e.overstretch = true;
  assert.equal(solve(l, [[start(0), end(90)]]).fitness, 3);
});

test("priorities: lower priorities stretch first", () => {
  // Natural 70 in 78: the space expansion (priority 0) can take 5, the
  // letterspacing (priority 1) the other 3.
  const l = line("ab cd ef", 0, 78);
  l.expansions[0].stretch = 5;
  l.expansions[1].stretch = 0;
  l.expansions.push({ after: 0, count: 0, kind: "letter", natural: 0, shrink: 0, stretch: 100, priority: 1 });
  const s = solve(l, [[start(0), end(78)]]);
  nearAll(s.widths, [10, 5, 3]);
  near(s.xs[1], 13);
});

test("letterspacing may shrink below zero", () => {
  const l = line("abcd", 0, 37);
  for (const after of [0, 1, 2]) l.expansions.push({ after, count: 0, kind: "letter", natural: 0, shrink: 2, stretch: 0, priority: 1 });
  const s = solve(l, [[start(0), end(37)]]);
  assert.equal(s.feasible, true);
  nearAll(s.xs, [0, 9, 18, 27]);
});

test("a glyph that is its own expansion: parts by priority, and pins at its center", () => {
  // "ab" with b scalable: a width part (priority 2, up to 4) before a scale
  // part (priority 3, up to 10). Natural 20 in 26 needs 6: 4 + 2.
  const l = line("ab", 0, 26);
  l.expansions.push({ after: 0, count: 1, kind: "glyph", natural: 10, shrink: 0, stretch: 4, priority: 2,
    more: [{ priority: 3, shrink: 0, stretch: 10 }] });
  const s = solve(l, [[start(0), end(26)]]);
  nearAll(s.widths, [16]);
  nearAll(s.parts[0], [4, 2]);
  // Pinning b's center at 50 places the glyph expansion's center there.
  const pinned = solve(line("ab"), [[itemPin(1, 50, { required: true })]]);
  near(pinned.xs[1] + 5, 50);
  const own = line("ab");
  own.expansions.push({ after: 0, count: 1, kind: "glyph", natural: 12, shrink: 0, stretch: 0 });
  own.naturalWidth = 22;
  const scaled = solve(own, [[itemPin(1, 50, { required: true })]]);
  near(scaled.xs[1] + 6, 50);
});

test("overstretch without any stretch shares by natural width, infinitely bad", () => {
  const l = line("ab cd ef");
  for (const e of l.expansions) e.overstretch = true;
  const s = solve(l, [[start(0), end(100)]]);
  nearAll(s.widths, [20, 20]);
  // The two spaces (10) grow by 30: 10000 plus a ratio of 3 against natural.
  near(s.cost.total, 10000 + 100 * 3 ** 3);
});
