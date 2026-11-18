// shaper.js with harfbuzzjs and Noto Naskh Arabic: direction, context and
// mark offsets (plan-scripts.md, A.3 and A.4).

import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import * as hb from "harfbuzzjs";
import { compose, createFrame } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";

const { loadFont, shape } = shaperOf(hb);

const read = (path) => fs.readFileSync(new URL(`../${path}`, import.meta.url));
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const style = { font: naskh, fontSize: 10 };
const arabic = (text, extra = {}) => shape({ text, style, direction: "rtl", script: "Arab", ...extra });
// Noto Naskh draws a letter's dots as marks of their own: the letters alone.
const bases = (items) => items.filter((item) => item.width > 0);

test("right-to-left text comes in logical order, a letter's forms by its neighbours", () => {
  const items = arabic("بيت بب");
  const chars = items.map((item) => item.char);
  assert.deepEqual(chars, [...chars].sort((a, b) => a - b), "chars ascend");
  assert.equal(items[0].char, 0);
  assert.equal(items.find((item) => item.isSpace).char, 3);
  // Beh alone, initial and final are different glyphs.
  const [alone] = bases(arabic("ب"));
  const [initial, final] = bases(arabic("بب"));
  assert.equal(new Set([alone.gid, initial.gid, final.gid]).size, 3);
});

test("context: a letter joins across a segment's end, as in the whole word", () => {
  const word = "بيت";
  const whole = arabic(word);
  const before = arabic(word.slice(0, 2), { context: { text: word, start: 0 } });
  const after = arabic(word.slice(2), { context: { text: word, start: 2 } });
  assert.deepEqual([...before, ...after].map((item) => item.gid), whole.map((item) => item.gid));
  assert.ok(after.every((item) => item.char === 0), "chars index the segment's own text");
  const alone = bases(arabic(word.slice(0, 2)));
  assert.notEqual(alone[1].gid, bases(whole)[1].gid, "without context, yeh is final");
});

test("a mark follows its base, offset by HarfBuzz, and is set at the base's left edge in right-to-left text", () => {
  const text = "لمّا";
  const items = arabic(text);
  const k = items.findIndex((item) => item.dx !== undefined);
  assert.ok(k > 0, "a mark with an offset");
  const [base, mark] = [items[k - 1], items[k]];
  assert.equal(mark.char, base.char, "one cluster");
  assert.equal(mark.width, 0);
  assert.ok(mark.dy < 0 || mark.dy > 0);

  const paragraph = { text, style: { font: naskh, fontSize: 10, leading: 12, direction: "rtl" } };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 200, 100), { shape }).lines;
  const set = line.items.filter((item) => item.char === base.char);
  assert.equal(set.length, 2);
  assert.ok(Math.abs(set[1].x - set[0].x) < 1e-9, "the mark's pen is its base's left edge");
});

test("left-to-right text shapes as before, the script and direction now given", () => {
  const given = shape({ text: "Call me", style, direction: "ltr", script: "Latn" });
  const guessed = shape({ text: "Call me", style });
  assert.deepEqual(given.map((item) => [item.gid, item.char, item.width]), guessed.map((item) => [item.gid, item.char, item.width]));
});

test("brackets are mirrored in right-to-left text: an opening one is drawn as a closing one", () => {
  const ltr = (text) => shape({ text, style, direction: "ltr" })[0].gid;
  assert.equal(arabic("(")[0].gid, ltr(")"));
  assert.equal(arabic("»")[0].gid, ltr("«"));
});

test("a letter a tatweel can't go before, inside a ligature of separate glyphs, is marked noTatweel", () => {
  // Noto Naskh's lam-alef is two glyphs of rlig: lam and alef in forms for
  // each other. Seen and lam join plainly; seen, first, and meem, after
  // alef, join nothing before them.
  const items = bases(arabic("سلام"));
  assert.deepEqual(items.map((item) => [item.char, Boolean(item.noTatweel)]), [[0, true], [1, false], [2, true], [3, true]]);
  assert.ok(shape({ text: "Call me", style }).every((item) => item.noTatweel === undefined), "only joining letters");
});
