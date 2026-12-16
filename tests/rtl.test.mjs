// Right-to-left paragraphs in the engine (plan-scripts.md, milestone A), with
// a stand-in shaper: letters 10 wide, spaces 5, one item per character, in
// logical order as the real shaper gives them.
//
// The main check: a right-to-left paragraph is the left-to-right one
// mirrored around the frame's centre, with its wraps mirrored and its left
// and right indents swapped.

import { test } from "node:test";
import assert from "node:assert/strict";
import { compose, createFrame, rectangle } from "../src/engine.js";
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
  return compose({ paragraphs }, frame, { checkFast: true, shape, hyphenate, modifiers: registry }).lines;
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
  "justify + center": [["justify"], ["align-center"]],
  "semi justify": [["semi-justify"]],
  "alternate left-right rag": [["alternate-left-right-rag"]],
  "soft justify": [["soft-justify"]],
  "rag pattern": [["rag-pattern"]],
  "rag no word on air": [["rag-no-word-on-air"]],
  "center on a word space": [["center-on-word-space"]],
  "dropline indent + alternate justified rag": [["dropline-indent"], ["alternate-justified-rag"]],
  "short last line to end": [["short-last-line-to-end"]],
  "run-in + justify": [["justify"], ["run-in-paragraphs"]],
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

test("run-in between paragraphs in opposite directions: the second takes the rest of the row, from its own start, its mark between the two", () => {
  const ink = (line) => {
    const visible = line.items.filter((item) => !item.isSpace);
    return [Math.min(...visible.map((item) => item.x)), Math.max(...visible.map(right))];
  };
  const shared = (directions) => {
    const lines = set("aaa bb cccc d ee fff\nqq rrr s tttt uu vvv", directions, { modifiers: [["justify"], ["run-in-paragraphs", { indent: 6 }]] });
    const k = lines.findIndex((line) => line.meta.runIn);
    assert.ok(k > 0, `${directions}: runs in`);
    assert.equal(lines[k].baseline, lines[k - 1].baseline);
    // The mark is between the paragraphs: the run-in line's item nearest the
    // previous paragraph, a space from it.
    const mark = lines[k].items.find((item) => item.char === -1);
    const text = lines[k].items.filter((item) => item.char >= 0 && !item.isSpace);
    const [prevLeft, prevRight] = ink(lines[k - 1]);
    if (directions[0] === "ltr") {
      near(mark.x, prevRight + 5, `${directions}: mark a space after the first paragraph`);
      assert.ok(text.every((item) => item.x >= right(mark) + 5 - 1e-6), `${directions}: text past the mark`);
    } else {
      near(right(mark), prevLeft - 5, `${directions}: mark a space before the first paragraph`);
      assert.ok(text.every((item) => right(item) <= mark.x - 5 + 1e-6), `${directions}: text past the mark`);
    }
    return [ink(lines[k - 1]), ink(lines[k])];
  };
  const [x0, x1] = [FRAME[0], FRAME[0] + FRAME[2]];
  // Left to right, then right to left: the Arabic starts at the right, one
  // indent in, and stops a space short of the English.
  const [before, after] = shared(["ltr", "rtl"]);
  near(before[0], x0 + 6, "the first's last line starts one indent in");
  near(after[1], x1 - 6, "the second starts one indent in from the right");
  assert.ok(after[0] >= before[1] + 5 - 1e-6, `no overlap: ${before} then ${after}`);
  // And the other way round, mirrored.
  const [rtlBefore, ltrAfter] = shared(["rtl", "ltr"]);
  near(rtlBefore[1], axis - before[0]);
  near(ltrAfter[0], axis - after[1]);
  near(ltrAfter[1], axis - after[0]);
});

test("dropline indent between paragraphs in opposite directions: the second starts below where the first ended", () => {
  for (const directions of [["ltr", "rtl"], ["rtl", "ltr"]]) {
    const lines = set("aaa bb cccc d ee fff\nqq rrr s tttt uu vvv", directions, { modifiers: [["dropline-indent"]] });
    const first = lines.findIndex((line) => line.paragraph === 1);
    const ended = lines[first - 1];
    const visible = (line) => line.items.filter((item) => !item.isSpace);
    const end = directions[0] === "ltr" ? Math.max(...visible(ended).map(right)) : Math.min(...visible(ended).map((item) => item.x));
    const start = directions[1] === "ltr" ? Math.min(...visible(lines[first]).map((item) => item.x)) : Math.max(...visible(lines[first]).map(right));
    near(start, end, `${directions}`);
  }
});

test("dropline indent: a negative offset starts back under the previous end; too little room left starts a new line", () => {
  const text = "aaa bb cccc d ee fff\nqq rrr s tttt uu vvv";
  const visible = (line) => line.items.filter((item) => !item.isSpace);
  const second = (lines) => lines[lines.findIndex((line) => line.paragraph === 1)];
  const plain = set(text, "ltr", { modifiers: [["dropline-indent"]] });
  const ended = Math.max(...visible(plain[plain.findIndex((line) => line.paragraph === 1) - 1]).map(right));
  near(Math.min(...visible(second(plain)).map((item) => item.x)), ended, "offset 0");
  const back = set(text, "ltr", { modifiers: [["dropline-indent", { offset: -5 }]] });
  near(Math.min(...visible(second(back)).map((item) => item.x)), ended - 5, "offset -5");
  near(second(back).span.x0, ended - 5, "span starts at the offset");
  const fresh = set(text, "ltr", { modifiers: [["dropline-indent", { newLineBelow: 100 }]] });
  near(second(fresh).span.x0, FRAME[0], "new line");
  assert.equal(second(fresh).meta.droplineIndentX, "wrapped");
  const least = set(text, "ltr", { modifiers: [["dropline-indent", { offset: -200, minIndent: 12 }]] });
  near(second(least).span.x0, FRAME[0] + 12, "minimum indent");
  const both = set(text, "ltr", { modifiers: [["dropline-indent", { newLineBelow: 100, minIndent: 12 }]] });
  near(second(both).span.x0, FRAME[0] + 12, "new line at the minimum indent");
  assert.equal(second(both).meta.droplineIndentX, "wrapped");
});
