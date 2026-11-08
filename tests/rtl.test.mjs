// Right-to-left paragraphs in the engine (plan-scripts.md, milestone A), with
// a stand-in shaper: letters 10 wide, spaces 5, one item per character, in
// logical order as the real shaper gives them.
//
// The main check: a right-to-left paragraph is the left-to-right one
// mirrored around the frame's centre, with its wraps mirrored and its left
// and right indents swapped.

import { test } from "node:test";
import assert from "node:assert/strict";
import { compose, createFrame, rectangle } from "../engine.js";
import modifierList from "../modifiers/index.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);

function shape({ text }) {
  return [...text].map((char, k) => ({
    kind: "glyph", gid: 0, char: k, font, size: 10, width: char === " " ? 5 : 10, ascent: 8, descent: 2,
    isSpace: char === " ", x: 0,
  }));
}

const TEXT = "aaa bb cccc d ee fff gg hhhh i jj kkk ll mmmm n oo ppp\nqq rrr s tttt uu vvv";
const FRAME = [30, 10, 140, 400]; // not at 0, so the axis is tested

function set(text, direction, { modifiers = [], wraps = [], side, indents, hyphenate, ...style } = {}) {
  const paragraphs = text.split("\n").map((t, k) => ({
    text: t,
    style: {
      font, fontSize: 10, leading: 12, direction: Array.isArray(direction) ? direction[k] : direction, indents,
      modifiers: modifiers.map(([id, params = {}]) => ({ id, enabled: true, params })), ...style,
    },
  }));
  const frame = createFrame(...FRAME, { wraps: wraps.map((points) => ({ points, offset: 2 })), side });
  return compose({ paragraphs }, frame, { shape, hyphenate, modifiers: registry }).lines;
}

const axis = 2 * FRAME[0] + FRAME[2];
const mirror = (points) => points.map(([x, y]) => [axis - x, y]);
const right = (item) => item.x + (item.drawnWidth ?? item.width);

function assertMirrored(ltr, rtl, what) {
  assert.equal(rtl.length, ltr.length, `${what}: line count`);
  ltr.forEach((a, l) => {
    const b = rtl[l];
    assert.equal(b.direction, "rtl");
    assert.equal(a.direction, "ltr");
    assert.deepEqual([b.start, b.end, b.break, b.baseline], [a.start, a.end, a.break, a.baseline], `${what}: line ${l}`);
    near(b.span.x0, axis - a.span.x1, `${what}: line ${l} span x0`);
    near(b.span.x1, axis - a.span.x0, `${what}: line ${l} span x1`);
    near(b.align, a.align, `${what}: line ${l} align`);
    a.items.forEach((item, k) => near(b.items[k].x, axis - right(item), `${what}: line ${l} item ${k}`));
    assert.equal(b.pins.length, a.pins.length);
    a.pins.forEach((pin, k) => near(b.pins[k].x, axis - pin.x, `${what}: line ${l} pin ${k}`));
  });
}

const STACKS = {
  "none": [],
  "justify": [["justify"]],
  "justify + center": [["justify"], ["center"]],
  "semi justify": [["semi-justify"]],
  "alternate rag": [["alternate-rag"]],
  "soft justify": [["soft-justify"]],
  "swiss rag": [["swiss-rag"]],
  "supported rag": [["supported-rag"]],
  "space axis": [["space-axis"]],
  "continue x + alternate justify": [["continue-x"], ["alternate-justify"]],
  "short last line to end": [["short-last-right"]],
  "run-in + justify": [["justify"], ["run-in"]],
};

for (const composer of ["single-line", "paragraph"]) {
  for (const [name, modifiers] of Object.entries(STACKS)) {
    test(`${composer}, ${name}: right to left is left to right mirrored`, () => {
      const options = { modifiers, composer, wordSpacing: { min: 0.8, desired: 1, max: 1.5 } };
      assertMirrored(set(TEXT, "ltr", options), set(TEXT, "rtl", options), name);
    });
  }
}

test("wraps stay where they are: a wrap on the right of a right-to-left paragraph is the mirror of one on the left", () => {
  const wrap = rectangle(30, 30, 50, 60);
  for (const side of ["both", "largest", "left", "right"]) {
    const ltr = set(TEXT, "ltr", { wraps: [wrap], side, modifiers: [["justify"]] });
    const flipped = { both: "both", largest: "largest", left: "right", right: "left" }[side];
    const rtl = set(TEXT, "rtl", { wraps: [mirror(wrap)], side: flipped, modifiers: [["justify"]] });
    assertMirrored(ltr, rtl, `wrap to ${side}`);
  }
});

test("indents are physical, as InDesign's; the first line's is at the start, the right", () => {
  const ltr = set(TEXT, "ltr", { indents: { left: 20, right: 5, firstLine: 7 }, modifiers: [["justify"]] });
  const rtl = set(TEXT, "rtl", { indents: { left: 5, right: 20, firstLine: 7 }, modifiers: [["justify"]] });
  assertMirrored(ltr, rtl, "indents");
  near(rtl[0].span.x1, FRAME[0] + FRAME[2] - 27);
  near(rtl[1].span.x1, FRAME[0] + FRAME[2] - 20);
  near(rtl[1].span.x0, FRAME[0] + 5);
});

test("a flush-start right-to-left line ends at its span's right and its first letter is rightmost", () => {
  const [line] = set("aa bb", "rtl");
  near(right(line.items[0]), line.span.x1);
  assert.ok(line.items[1].x < line.items[0].x);
});

test("direction auto: each paragraph its own, from its first letter", () => {
  const lines = set("سلام عليكم\nCall me\n«قال» hello", "auto");
  assert.deepEqual(lines.map((line) => line.direction), ["rtl", "ltr", "rtl"]);
});

test("ltr and rtl paragraphs share a row around a wrap: each takes the span at its start that's left", () => {
  const wrap = rectangle(90, 0, 20, 400); // spans 30–88 and 112–170, offset 2
  const both = { wraps: [wrap] };
  const [a, b] = set("aa\nbb", ["ltr", "rtl"], both);
  assert.equal(b.baseline, a.baseline);
  assert.deepEqual([a.span.x0, b.span.x0], [30, 112]);
  near(right(b.items[0]), 170);
  const [c, d] = set("aa\nbb", ["rtl", "ltr"], both);
  assert.equal(d.baseline, c.baseline);
  assert.deepEqual([c.span.x0, d.span.x0], [112, 30]);
  // A third paragraph starts a new row.
  const lines = set("aa\nbb\ncc", ["ltr", "rtl", "ltr"], both);
  assert.ok(lines[2].baseline > lines[1].baseline);
});

test("joining scripts: no letter spacing and no hyphen between letters that join", () => {
  const letterSpacing = { min: 0, desired: 0.1, max: 0.2 };
  const [arabic] = set("بببب", "rtl", { letterSpacing });
  const [latin] = set("aaaa", "ltr", { letterSpacing });
  assert.equal(arabic.expansions.filter((e) => e.kind === "letter").length, 0);
  assert.equal(latin.expansions.filter((e) => e.kind === "letter").length, 3);

  const hyphenation = { enabled: true, minWord: 2, minBefore: 1, minAfter: 1 };
  const hyphenate = (text) => [...text].map((_, k) => k).filter((k) => k > 0);
  const breaks = (text, direction) => set(text, direction, { hyphenation, hyphenate }).map((line) => line.break);
  assert.ok(breaks("aaaaaaaaaaaaaaaaaaaa", "ltr").includes("hyphen"));
  assert.ok(!breaks("بببببببببببببببببببب", "rtl").includes("hyphen"));
});
