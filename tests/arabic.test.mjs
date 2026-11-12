// Arabic joining and kashida (plan-scripts.md, milestone C): arabic.js, and
// the engine with a stand-in shaper (letters 10 wide, spaces 5, one item per
// character, gid its code point).

import { test } from "node:test";
import assert from "node:assert/strict";
import { joiningGroup, joiningType, kashidaPoints } from "../arabic.js";
import { compose, createFrame, tatweelCopies } from "../engine.js";
import modifierList from "../modifiers/index.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);
const right = (item) => item.x + (item.drawnWidth ?? item.width);
const points = (text) => kashidaPoints(text).map(({ char, priority }) => [text[char], priority]);

test("joining types and groups, from Unicode's ArabicShaping.txt", () => {
  assert.deepEqual(["ب", "ا", "ـ", "ء", "ّ", "‍", " ", "a"].map(joiningType), ["D", "R", "C", "U", "T", "T", "U", "U"]);
  assert.deepEqual(["س", "ش", "ى", "ة", "ک"].map(joiningGroup), ["SEEN", "SEEN", "YEH", "TEH_MARBUTA", "GAF"]);
  assert.equal(joiningGroup("ء"), null);
});

test("kashida points: the best join of each word by priority, the last of equals", () => {
  assert.deepEqual(points("سلام"), [["ل", 1]], "after seen");
  assert.deepEqual(points("محمد"), [["د", 2]], "before final dal");
  assert.deepEqual(points("كتاب"), [["ا", 3]], "before final alef");
  assert.deepEqual(points("بير"), [["ي", 4]], "before medial beh-like before reh");
  assert.deepEqual(points("حقوق"), [["و", 5]], "before final waw");
  assert.deepEqual(points("بيت"), [["ت", 6]], "any other join, the last");
  assert.deepEqual(points("الإنسان والسلام"), [["ا", 1], ["ل", 1]], "after the seen in each");
});

test("kashida points: never inside lam-alef, between letters that don't join, or outside Arabic", () => {
  assert.deepEqual(points("لا"), []);
  assert.deepEqual(points("دار"), [], "dal and reh join nothing after them");
  assert.deepEqual(points("Call me"), []);
  assert.deepEqual(points("a"), []);
});

test("kashida points: a join the font doesn't allow gives way to the word's next best", () => {
  // سلام: after seen (1) not allowed, then before alef is lam-alef, so none.
  // محمد: before final dal (2) not allowed, so the last of the others (6).
  const text = "سلام محمد";
  const notAt = (chars) => (char) => !chars.includes(char);
  const pts = (allowed) => kashidaPoints(text, allowed).map(({ char, priority }) => [char, priority]);
  assert.deepEqual(pts(), [[1, 1], [8, 2]]);
  assert.deepEqual(pts(notAt([1, 8])), [[7, 6]]);
  assert.deepEqual(pts(notAt([8, 7])), [[1, 1], [6, 6]]);
});

test("tatweel copies: as few as cover the gap, at their own width, overlapping evenly; one narrowed for a narrow gap", () => {
  assert.deepEqual(tatweelCopies(4, 10), [{ offset: 0, slot: 4, scaleX: 0.4 }]);
  assert.deepEqual(tatweelCopies(10, 10), [{ offset: 0, slot: 10, scaleX: 1 }]);
  const copies = tatweelCopies(25, 10);
  assert.equal(copies.length, 3);
  assert.ok(copies.every((c) => c.scaleX === 1));
  copies.forEach((c, k) => near(c.offset, k * 7.5));
  near(copies.reduce((sum, c) => sum + c.slot, 0), 25, "the slots tile the gap");
  near(copies.at(-1).offset + 10, 25, "the last ends at the gap's end");
});

test("kashida points: marks stay with their letter, so kashida goes after them", () => {
  const text = "لمّا";
  assert.deepEqual(kashidaPoints(text), [{ char: 3, priority: 3 }]); // after the shadda, before alef
});

function shape({ text }) {
  return [...text].map((char, k) => ({
    kind: "glyph", gid: char.codePointAt(0), char: k, font, size: 10, width: char === " " ? 5 : 10, ascent: 8, descent: 2,
    isSpace: char === " ", x: 0,
  }));
}

// A modifier in the stack, by id, with params, or as [id, its own params].
function set(text, { direction = "rtl", width = 100, modifiers = ["justify"], kashida = { enabled: true, max: 1 }, extra = {}, params = {}, ...style } = {}) {
  const use = (m) => (Array.isArray(m) ? { id: m[0], enabled: true, params: m[1] } : { id: m, enabled: true, params });
  const paragraphs = text.split("\n").map((t) => ({
    text: t,
    style: { font, fontSize: 10, leading: 12, direction, kashida, modifiers: modifiers.map(use), ...style },
  }));
  return compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape, modifiers: { ...registry, ...extra } }).lines;
}

// Six words with a kashida point each, 30 or 40 wide.
const TEXT = "سلام محمد كتاب بيت سلام محمد كتاب بيت سلام محمد";

test("justified with kashida, word spaces stay as they are and the kashidas fill the line", () => {
  const lines = set(TEXT, { width: 100 });
  const justified = lines.slice(0, -1);
  assert.ok(justified.some((line) => line.meta.kashida > 0));
  for (const line of justified) {
    const spaces = line.items.filter((item, k) => item.isSpace && k < line.items.length - 1);
    for (const space of spaces) near(space.drawnWidth ?? space.width, 5, "word space");
    const visible = line.items.filter((item) => !item.isSpace);
    near(Math.min(...visible.map((item) => item.x)), line.span.x0);
    near(Math.max(...visible.map(right)), line.span.x1);
  }
  const off = set(TEXT, { width: 100, kashida: { enabled: false } });
  assert.ok(off.some((line) => line.meta.wordSpace > 1.01), "without kashida, word spaces stretch");
  assert.ok(off.every((line) => line.meta.kashida === undefined));
});

test("the Kashida modifier turns kashida on, up to that many ems, with the paragraph's off", () => {
  const off = set(TEXT, { width: 100, kashida: { enabled: false } });
  const on = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 0.5 }], "justify"] });
  assert.ok(off.every((line) => line.meta.kashida === undefined), "off without it");
  assert.ok(on.some((line) => line.meta.kashida > 0), "on with it");
  const [first] = set("سلام محمد كتاب", { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 0.5 }], "justify"] });
  for (const item of first.items.filter((item) => item.kashida)) near(item.drawnWidth, 5, "at most 0.5 em");
  const alone = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: ["kashida"] });
  assert.ok(alone.every((line) => line.items.every((item) => !item.kashida)), "on its own, ragged");
});

test("the Kashida modifier with Soft justify, above it or below: kashida first, none on the last line", () => {
  const soft = (modifiers) => set(TEXT, { width: 100, kashida: { enabled: false }, modifiers });
  const above = soft([["kashida", { max: 1 }], ["soft-justify", { zone: 0 }]]);
  const below = soft([["soft-justify", { zone: 0 }], ["kashida", { max: 1 }]]);
  const without = soft([["soft-justify", { zone: 0 }]]);
  assert.ok(above.some((line) => line.meta.kashida > 0));
  assert.ok(without.every((line) => line.meta.kashida === undefined));
  for (const line of above.slice(0, -1)) {
    const spaces = line.items.filter((item, k) => item.isSpace && k < line.items.length - 1);
    if (line.meta.kashida > 0) for (const space of spaces) near(space.drawnWidth ?? space.width, 5, "word space");
  }
  assert.ok(above.at(-1).items.every((item) => !item.kashida), "last line");
  assert.equal(JSON.stringify(below.map((l) => l.items.map((i) => [i.x, i.drawnWidth]))), JSON.stringify(above.map((l) => l.items.map((i) => [i.x, i.drawnWidth]))));
});

test("a kashida narrower than a tatweel is one, narrowed to its gap; none on a last line or a ragged one", () => {
  const lines = set(TEXT, { width: 100 });
  const line = lines.find((l) => l.meta.kashida > 0);
  const k = line.items.findIndex((item) => item.kashida);
  const [before, tatweel, after] = line.items.slice(k - 1, k + 2);
  assert.equal(tatweel.gid, 0x0640);
  assert.equal(tatweel.char, -1);
  near(tatweel.scaleX, tatweel.drawnWidth / 10);
  // Right to left: the letter before is to the right, the one after to the left.
  near(right(tatweel), before.x);
  near(right(after), tatweel.x);
  assert.ok(lines.at(-1).items.every((item) => !item.kashida), "last line");
  assert.ok(set(TEXT, { modifiers: [] }).every((l) => l.items.every((item) => !item.kashida)), "ragged");
});

test("a kashida wider than a tatweel is copies of it at its own width, filling the gap and never past it", () => {
  // One word on a line, 80 wide in 135: its kashida is 55, six tatweels 10
  // wide, overlapping. Each is drawn rightwards from its x, so whichever way
  // the text runs, none may reach past the gap's right end, into the letter
  // there.
  for (const direction of ["rtl", "ltr"]) {
    const [line] = set("سلامسلام سلامسلام", { width: 135, direction, kashida: { enabled: true, max: 10 } });
    const k = line.items.findIndex((item) => item.kashida);
    const copies = line.items.filter((item) => item.kashida);
    assert.equal(copies.length, 6, direction);
    assert.ok(copies.every((item) => item.scaleX === 1 && item.dx === undefined));
    const [before, after] = [line.items[k - 1], line.items[k + copies.length]];
    const [x0, x1] = direction === "rtl" ? [right(after), before.x] : [right(before), after.x];
    near(x1 - x0, 55, "the gap");
    near(copies.reduce((sum, item) => sum + item.drawnWidth, 0), 55, "the slots tile it");
    for (const item of copies) {
      assert.ok(item.x >= x0 - 1e-6 && item.x + item.width <= x1 + 1e-6, `${direction}: drawn inside the gap`);
    }
    // In the text's order: right to left, the first copy is the rightmost.
    const xs = copies.map((item) => item.x);
    assert.deepEqual(xs, [...xs].sort((a, b) => (direction === "rtl" ? b - a : a - b)), direction);
  }
});

test("a letter the shaper marks noTatweel takes no kashida: the word's next best join does", () => {
  // محمد's best is before its final dal; with dal marked, the last other join.
  const marking = (input) => shape(input).map((item) => (input.text[item.char] === "د" ? { ...item, noTatweel: true } : item));
  const paragraphs = [{ text: "محمد محمد محمد", style: { font, fontSize: 10, leading: 12, direction: "rtl", kashida: { enabled: true, max: 1 }, modifiers: [{ id: "justify", enabled: true, params: {} }] } }];
  const [line] = compose({ paragraphs }, createFrame(0, 0, 100, 1000), { checkFast: true, shape: marking, modifiers: registry }).lines;
  const before = line.items.map((item, k) => (item.kashida && !line.items[k - 1].kashida ? line.items[k - 1].char : null)).filter((c) => c !== null);
  assert.ok(before.length > 0);
  for (const char of before) assert.equal("محمد محمد"[char + 1], "م", "before the second meem, not the dal");
});

test("kashida stretches up to its max, then word spaces take the rest", () => {
  // The first line, 85 wide naturally, justified to 100: two kashidas of at
  // most 5, then the word space.
  const [first] = set("سلام محمد كتاب", { width: 100, kashida: { enabled: true, max: 0.5 } });
  const kashidas = first.items.filter((item) => item.kashida);
  assert.equal(kashidas.length, 2);
  for (const item of kashidas) near(item.drawnWidth, 5, "each kashida at its max");
  near(first.meta.wordSpace, 2, "the space takes the rest");
});

test("hooks never see the tatweels; a right-to-left line with kashida is the left-to-right one mirrored", () => {
  const seen = [];
  const spy = { id: "spy", paragraphEnd: (lines) => { seen.push(lines.some((l) => l.items.some((item) => item.kashida))); } };
  set(TEXT, { modifiers: ["justify", "spy"], extra: { spy } });
  assert.deepEqual(seen, [false]);
  const rtl = set(TEXT, { direction: "rtl" });
  const ltr = set(TEXT, { direction: "ltr" });
  rtl.forEach((line, l) => {
    assert.equal(line.items.length, ltr[l].items.length);
    line.items.forEach((item, k) => near(item.x, 100 - right(ltr[l].items[k]), `line ${l} item ${k}`));
  });
});

test("the paragraph composer stays bounded when kashida lets every line stretch far", () => {
  // With room to stretch, every line from a break is within tolerance, and
  // nodes reaching a break with different line numbers multiplied until the
  // demo ran out of memory. At most 8 go on from each break.
  let setups = 0;
  const count = { id: "count", lineSpan: () => { setups++; } };
  const text = Array(30).fill(TEXT).join(" ");
  const breaks = text.split(" ").length;
  const lines = set(text, { width: 100, composer: "paragraph", kashida: { enabled: true, max: 20 }, modifiers: ["justify", "count"], extra: { count } });
  assert.ok(lines.length > 50);
  assert.ok(setups <= 8 * breaks, `${setups} line setups for ${breaks} breaks`);
});

test("nodes at one break share their tentative lines, unless a hook reads the line's number", () => {
  // A hook that only reads ctx.lineIndex changes nothing in the lines, but
  // stops the sharing, so lines are tried (pins runs) once a node.
  const run = (reads) => {
    let evaluations = 0;
    const count = { id: "count", pins: (line, ctx) => { evaluations++; if (reads) void ctx.lineIndex; return []; } };
    const text = Array(30).fill(TEXT).join(" ");
    const lines = set(text, { width: 100, composer: "paragraph", kashida: { enabled: true, max: 20 }, modifiers: ["justify", "count"], extra: { count } });
    return { evaluations, lines: lines.map((line) => [line.baseline, line.items.map((item) => [item.char, item.x])]) };
  };
  const shared = run(false);
  const apart = run(true);
  assert.deepEqual(shared.lines, apart.lines);
  assert.ok(shared.evaluations * 2 < apart.evaluations, `${shared.evaluations} shared, ${apart.evaluations} apart`);
});

test("Direction sets the paragraph's direction, over its style's", () => {
  const xs = (lines) => lines.map((line) => line.items.map((item) => item.x));
  const rtl = set("سلام محمد", { direction: "rtl", modifiers: [] });
  const ltr = set("سلام محمد", { direction: "ltr", modifiers: [] });
  assert.notDeepEqual(xs(rtl), xs(ltr));
  assert.deepEqual(xs(set("سلام محمد", { direction: "ltr", modifiers: ["direction"], params: { direction: "rtl" } })), xs(rtl));
  assert.deepEqual(xs(set("سلام محمد", { direction: "rtl", modifiers: ["direction"], params: { direction: "ltr" } })), xs(ltr));
  assert.deepEqual(xs(set("سلام محمد", { direction: "ltr", modifiers: ["direction"], params: { direction: "auto" } })), xs(rtl), "auto, from its first letter");
});
