// Bidi in the engine (plan-scripts.md, milestone B), with a stand-in shaper:
// letters 10 wide, spaces 5, one item per character, in logical order as the
// real shaper gives them.
//
// The main check: each line's items, left to right, are its characters in
// the visual order bidi-js's own reordering gives (UAX #9, rules L1 and L2).

import { test } from "node:test";
import assert from "node:assert/strict";
import bidiFactory from "bidi-js";
import { compose, createFrame } from "../src/engine.js";
import { bidiOf } from "../src/bidi.js";
import modifierList from "../modifiers/index.js";

const bidi = bidiOf(bidiFactory());

const reference = bidiFactory();
const font = { ascender: 0.8, descender: -0.2, upem: 1000 };
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);
const right = (item) => item.x + (item.drawnWidth ?? item.width);

function shapeWith(fontOf = () => font) {
  return ({ text, style }) => [...text].map((char, k) => ({
    kind: "glyph", gid: 0, char: k, font: fontOf(style), size: 10, width: char === " " ? 5 : 10, ascent: 8, descent: 2,
    isSpace: char === " ", x: 0,
  }));
}

function set(text, direction, { width = 100, modifiers = [], shape = shapeWith(), withBidi = true, ...style } = {}) {
  const paragraphs = text.split("\n").map((t) => ({
    text: t,
    style: { font, fontSize: 10, leading: 12, direction, modifiers: modifiers.map((id) => ({ id, enabled: true, params: {} })), ...style },
  }));
  return compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape, bidi: withBidi ? bidi : null, modifiers: registry }).lines;
}

// The line's characters, left to right as set.
const visual = (line) => [...line.items].sort((a, b) => a.x - b.x).map((item) => item.char);

const TEXTS = [
  "عام 2026 هو عام جديد",
  "aa سس سس bb cc سس dd",
  "سس aa bb سس cc dd ee سس",
  "سس (aa bb) سس، 12 و 345",
  "The word «سلام» means peace, 1948.",
  "سس ⁦aa ⁧سس صص⁩ bb⁩ سس",
  "سس سس سس سس سس سس",
];

for (const composer of ["single-line", "paragraph"]) {
  for (const direction of ["ltr", "rtl", "auto"]) {
    for (const width of [60, 90, 140, 400]) {
      test(`${composer}, ${direction}, ${width} wide: each line in UAX #9's visual order`, () => {
        for (const text of TEXTS) {
          const levels = reference.getEmbeddingLevels(text, direction === "auto" ? undefined : direction);
          for (const line of set(text, direction, { width, composer, modifiers: ["justify"] })) {
            const first = line.items[0].char;
            const last = line.items.at(-1).char;
            // bidi-js's own L1 at a line's end indexes its line wrongly
            // when the line doesn't start the text (1.0.3 and 1.1.0), so it
            // gets the line alone, with the paragraph's levels.
            const alone = { levels: levels.levels.slice(first, last + 1), paragraphs: [{ start: 0, end: last - first, level: levels.paragraphs[0].level }] };
            const expected = reference.getReorderedIndices(text.slice(first, last + 1), alone).map((k) => k + first);
            assert.deepEqual(visual(line), expected, `${JSON.stringify(text)}, line from ${first}`);
          }
        }
      });
    }
  }
}

test("digits in Arabic read left to right; the line still starts at the right", () => {
  const [line] = set("سس 12 سس", "rtl", { width: 200 });
  const x = (char) => line.items.find((item) => item.char === char).x;
  assert.ok(x(3) < x(4), "1 left of 2");
  assert.ok(x(7) < x(6) && x(6) < x(3) && x(4) < x(1) && x(1) < x(0));
  near(right(line.items[0]), line.span.x1);
  assert.equal(line.meta.reordered, true);
});

test("an Arabic word in English reads right to left, in its place", () => {
  const [line] = set("aa سس bb", "ltr", { width: 200 });
  const x = (char) => line.items.find((item) => item.char === char).x;
  assert.ok(x(1) < x(4) && x(4) < x(3) && x(3) < x(6));
});

test("rule L1: a space ending a line takes the paragraph's level, so it stays at the line's end", () => {
  const [line] = set("سس سس سس سس", "ltr", { width: 55 });
  assert.equal(line.items.length, 6);
  const visible = line.items.filter((item) => !item.isSpace);
  near(Math.min(...visible.map((item) => item.x)), line.span.x0, "ink starts at the span");
  near(line.items[5].x, 45, "the trailing space after the ink");
  assert.equal(line.items[5].level, 0);
  assert.equal(line.items[2].level, 1);
});

test("a justified mixed line keeps both edges after reordering", () => {
  for (const direction of ["ltr", "rtl"]) {
    const lines = set("سس aa سس bb cc سس dd سس ee سس ff gg سس", direction, { width: 120, modifiers: ["justify"] });
    assert.ok(lines.some((line) => line.meta.reordered), "some line reordered");
    for (const line of lines.slice(0, -1)) {
      const visible = line.items.filter((item) => !item.isSpace);
      near(Math.min(...visible.map((item) => item.x)), line.span.x0, `${direction}: left edge`);
      near(Math.max(...visible.map(right)), line.span.x1, `${direction}: right edge`);
    }
  }
});

test("a line in one direction isn't marked reordered; without options.bidi nothing is reordered", () => {
  assert.ok(set("سس سس سس", "rtl").every((line) => !line.meta.reordered));
  assert.ok(set("aa bb cc", "ltr").every((line) => !line.meta.reordered));
  const [line] = set("aa سس bb", "ltr", { width: 200, withBidi: false });
  assert.equal(line.meta.reordered, undefined);
  assert.equal(line.items[0].level, undefined);
});

test("direction auto comes from bidi: the paragraph's first strong character", () => {
  assert.deepEqual(set("«سلام» hello\n12 hello سلام\n12", "auto", { width: 400 }).map((line) => line.direction), ["rtl", "ltr", "ltr"]);
});

test("fallback fonts: a script run the font lacks goes to the first fallback that has it; styleRuns can override", () => {
  const latin = { ...font, name: "latin", covers: (text) => !/\p{Script=Arabic}/u.test(text) };
  const arabic = { ...font, name: "arabic", covers: () => true };
  const fontOf = (style) => style.font;
  const text = "aa «سلام» bb";
  const fonts = (lines) => lines.flatMap((line) => line.items).map((item) => item.font.name).join(" ");
  const fallbacks = { font: latin, fallbackFonts: [arabic], width: 400, shape: shapeWith(fontOf) };
  assert.equal(fonts(set(text, "ltr", fallbacks)), "latin latin latin latin arabic arabic arabic arabic latin latin latin latin");
  assert.equal(fonts(set(text, "ltr", { ...fallbacks, fallbackFonts: [] })), Array(12).fill("latin").join(" "));
  const back = { id: "back", styleRuns: (runs) => runs.map((run) => ({ ...run, font: latin })) };
  const paragraphs = [{ text, style: { font: latin, fallbackFonts: [arabic], fontSize: 10, leading: 12, modifiers: [{ id: "back", enabled: true, params: {} }] } }];
  const lines = compose({ paragraphs }, createFrame(0, 0, 400, 100), { checkFast: true, shape: shapeWith(fontOf), bidi, modifiers: { back } }).lines;
  assert.ok(lines[0].items.every((item) => item.font === latin));
});

test("lineStart text at a line's end takes the paragraph's level: in Arabic ending in Latin, it ends the line on the left", () => {
  const tail = { id: "tail", lineStart: () => ({ text: "x", space: 7, at: "end" }) };
  const paragraphs = [{ text: "سس سس aa bb", style: { font, fontSize: 10, leading: 12, direction: "rtl", modifiers: [{ id: "tail", enabled: true, params: {} }] } }];
  const [line] = compose({ paragraphs }, createFrame(0, 0, 400, 100), { checkFast: true, shape: shapeWith(), bidi, modifiers: { tail } }).lines;
  const mark = line.items.find((item) => item.char === -1);
  assert.equal(mark.level, 1);
  const visible = line.items.filter((item) => !item.isSpace);
  near(mark.x, Math.min(...visible.map((item) => item.x)), "leftmost");
  const latin = line.items.filter((item) => item.char >= 6 && !item.isSpace);
  near(Math.min(...latin.map((item) => item.x)), right(mark) + 7, "a fixed space from the Latin");
});

test("pins hold in lines with both directions: such lines are solved in the order they read (B.4)", () => {
  // Center on a word space pins a word space, Center on a letter and Mesostic a letter, to an
  // axis; in a run reversed on the page, the pinned item used to move.
  const texts = [
    "aa bb سسس صصصصص ضض cc dd ee",
    "سس aa bbbbb c dddd سس صص ضض طط",
    "The word «سلام صصصصص» means peace, 1948 and 2026.",
    "سس 1 22 333 سس aa b cccc صص",
  ];
  const stacks = [
    [["center-on-word-space"]],
    [["justify"], ["center-on-word-space", { position: 30 }]],
    [["center-on-letter", { letter: "س" }]],
    [["center-on-letter", { letter: "b" }]],
    [["mesostic", { string: "سbص" }]],
  ];
  const center = (item) => item.x + (item.drawnWidth ?? item.width) / 2;
  let reordered = 0;
  for (const text of texts) for (const direction of ["ltr", "rtl"]) for (const width of [90, 140, 400]) for (const stack of stacks) {
    const paragraphs = [{ text, style: { font, fontSize: 10, leading: 12, direction, modifiers: stack.map(([id, params = {}]) => ({ id, enabled: true, params })) } }];
    for (const line of compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape: shapeWith(), bidi, modifiers: registry }).lines) {
      if (line.meta.reordered) reordered++;
      for (const pin of line.pins) {
        const what = `${JSON.stringify(text)} ${direction} ${width} ${stack.map(([id]) => id)}: ${pin.at} pin`;
        if (pin.at === "item") near(center(line.items[pin.item]), pin.x, what);
        if (pin.at === "expansion") {
          const e = line.expansions[pin.expansion];
          // The word space is the gap between the letters either side of
          // its spaces, on the page; the pin is where its two halves meet,
          // each stretched with its side, so somewhere in that gap.
          const inside = line.items.slice(e.after + 1, e.after + 1 + e.count);
          const from = Math.min(...inside.map((item) => item.x));
          const others = line.items.filter((item) => !item.isSpace);
          const left = Math.max(...others.filter((item) => item.x < from).map(right));
          const rightEdge = Math.min(...others.filter((item) => item.x >= from).map((item) => item.x));
          assert.ok(pin.x >= left - 1e-6 && pin.x <= rightEdge + 1e-6, `${what}: ${pin.x} not in ${left}–${rightEdge}`);
        }
      }
    }
  }
  assert.ok(reordered > 50, `${reordered} reordered lines`);
});

test("kashida in a right-to-left quote in English: each tatweel fills its gap, between the two letters", () => {
  const text = "aa bb «سلام محمد كتاب» cc dd ee «بيت سلام» ff gg hh ii";
  for (const width of [80, 120, 160]) {
    const paragraphs = [{ text, style: { font, fontSize: 10, leading: 12, direction: "ltr", kashida: { enabled: true, max: 1 }, modifiers: [{ id: "justify", enabled: true, params: {} }] } }];
    // Glyph ids are code points here, so the tatweel has one.
    const shape = (segment) => shapeWith()(segment).map((item, k) => ({ ...item, gid: segment.text.codePointAt(k) }));
    const lines = compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape, bidi, modifiers: registry }).lines;
    const tatweels = lines.flatMap((line) => line.items.filter((item) => item.kashida).map((item) => [line, item]));
    assert.ok(tatweels.length > 0, `${width}: some kashida`);
    for (const [line, tatweel] of tatweels) {
      const letters = line.items.filter((item) => !item.kashida && !item.isSpace);
      assert.ok(letters.some((item) => Math.abs(right(item) - tatweel.x) < 1e-6), `${width}: a letter ends where the tatweel starts`);
      assert.ok(letters.some((item) => Math.abs(item.x - right(tatweel)) < 1e-6), `${width}: a letter starts where it ends`);
      assert.ok(letters.every((item) => right(item) <= tatweel.x + 1e-6 || item.x >= right(tatweel) - 1e-6), `${width}: nothing under it`);
    }
  }
});

test("characterDirection sets spaces and punctuation in a direction; letters keep theirs", () => {
  const text = "\u0633\u0633 aa! \u0633\u0633";
  assert.deepEqual(visual(set(text, "rtl", { width: 400 })[0]), [8, 7, 6, 5, 3, 4, 2, 1, 0]);
  const pinned = (runs) => visual(compose({ paragraphs: [{ text, runs, style: { font, fontSize: 10, leading: 12, direction: "rtl" } }] },
    createFrame(0, 0, 400, 1000), { shape: shapeWith(), bidi, modifiers: registry }).lines[0]);
  assert.deepEqual(pinned([{ start: 5, end: 6, characterDirection: "ltr" }]), [8, 7, 6, 3, 4, 5, 2, 1, 0]);
  // On letters it does nothing.
  assert.deepEqual(pinned([{ start: 0, end: 2, characterDirection: "ltr" }, { start: 3, end: 5, characterDirection: "rtl" }]), [8, 7, 6, 5, 3, 4, 2, 1, 0]);
  // Later runs win where they overlap; digits keep their direction.
  assert.deepEqual(bidi.levels("ab 12 cd", "rtl", [{ start: 2, end: 6, direction: "rtl" }, { start: 2, end: 3, direction: "ltr" }]).levels.join(""), "22222122");
});

test("a space set in a direction at the paragraph's end stays with the word before it, not at the line's end (L1)", () => {
  const text = "\u0633\u0633 aa ";
  const lay = (runs, width = 400) => compose({ paragraphs: [{ text, runs, style: { font, fontSize: 10, leading: 12, direction: "rtl" } }] },
    createFrame(0, 0, width, 1000), { shape: shapeWith(), bidi, modifiers: registry }).lines;
  // Plain, the space ends the line, on its left.
  assert.deepEqual(visual(lay([])[0]), [5, 3, 4, 2, 1, 0]);
  // Set left to right, after the aa.
  assert.deepEqual(visual(lay([{ start: 5, end: 6, characterDirection: "ltr" }])[0]), [3, 4, 5, 2, 1, 0]);
  // Where a line breaks inside the paragraph, L1 still holds.
  const two = "\u0633\u0633 aa \u0633\u0633";
  const lines = compose({ paragraphs: [{ text: two, runs: [{ start: 5, end: 6, characterDirection: "ltr" }], style: { font, fontSize: 10, leading: 12, direction: "rtl" } }] },
    createFrame(0, 0, 50, 1000), { shape: shapeWith(), bidi, modifiers: registry }).lines;
  assert.ok(lines.length > 1);
  const space = lines[0].items.find((item) => item.char === 5);
  assert.equal(space.level, 1);
});
