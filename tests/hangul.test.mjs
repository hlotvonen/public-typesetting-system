// Korean line breaks, with a stand-in shaper: each syllable (grapheme) one
// item 10 wide, spaces 5. Lines break at spaces; a word too long for a line of
// its own breaks between syllables.

import { test as testOf } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import * as hb from "harfbuzzjs";
import { compose, createFrame } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { SAMPLES } from "../demo/samples.js";
import justify from "../modifiers/justify.js";
import koreanBreaks from "../modifiers/korean-breaks.js";
import avoidRunts from "../modifiers/avoid-runts.js";
import * as linebreak from "@cto.af/linebreak";
import { lineBreaksOf } from "../src/linebreak.js";

const font ={ ascender: 0.8, descender: -0.2, upem: 1000 };
const graphemes = new Intl.Segmenter("ko", { granularity: "grapheme" });
const LINE_SEPARATOR = String.fromCharCode(0x2028);

function shape({ text }) {
  return [...graphemes.segment(text)].map(({ segment, index }) => ({
    kind: "glyph", gid: 0, char: index, font, size: 10, width: segment === " " ? 5 : 10, ascent: 8, descent: 2,
    isSpace: segment === " ", x: 0,
  }));
}

const lineBreaks = lineBreaksOf(linebreak);
// Each case is set with the engine's own breaks and with UAX #14's
// (options.lineBreaks), which must agree on Korean.
let breaking = null;

function set(text, composer, { width = 40, modifiers = {}, ...more } = {}) {
  const style = {
    font, fontSize: 10, leading: 12, composer, ...more,
    modifiers: Object.keys(modifiers).map((id) => ({ id, enabled: true, params: {} })),
  };
  const frame = createFrame(0, 0, width, 1000);
  return compose({ paragraphs: [{ text, style }] }, frame, { checkFast: true, shape, modifiers, lineBreaks: breaking }).lines;
}

// Each line's text, up to where the next line starts.
const pieces = (lines, text) => lines.map((line, k) => text.slice(line.items[0].char, lines[k + 1]?.items[0].char ?? text.length));

for (const [label, given] of [["", null], ["UAX #14, ", lineBreaks]]) {
const test = (name, run) => testOf(`${label}${name}`, () => { breaking = given; try { run(); } finally { breaking = null; } });
for (const composer of ["paragraph", "single-line"]) {
  test(`${composer}: words that fit break at spaces only`, () => {
    const text = "가나 다라 마바 사아";
    const lines = set(text, composer);
    assert.deepEqual(pieces(lines, text), ["가나 ", "다라 ", "마바 ", "사아"]);
    assert.deepEqual(lines.map((line) => line.break), ["space", "space", "space", "end"]);
  });

  test(`${composer}: a word too long for a line breaks between syllables`, () => {
    const text = "가나다라마바사아자차";
    const lines = set(text, composer);
    assert.deepEqual(pieces(lines, text), ["가나다라", "마바사아", "자차"]);
    assert.deepEqual(lines.map((line) => line.break), ["inside", "inside", "end"]);
    assert.ok(lines.every((line) => !line.meta?.overflow));
  });

  test(`${composer}: a long word starts on its own line before it's broken`, () => {
    const text = "가나 다라마바사아자";
    assert.deepEqual(pieces(set(text, composer), text), ["가나 ", "다라마바", "사아자"]);
  });

  test(`${composer}: decomposed syllables stay whole`, () => {
    const text = "가나다라마바사아자차".normalize("NFD");
    const lines = pieces(set(text, composer), text).map((piece) => piece.normalize("NFC"));
    assert.deepEqual(lines, ["가나다라", "마바사아", "자차"]);
  });

  test(`${composer}: punctuation stays with the syllable before it`, () => {
    const text = "가나다라.";
    assert.deepEqual(pieces(set(text, composer), text), ["가나다", "라."]);
  });

  test(`${composer}: a forced line break still ends the line`, () => {
    const text = `가나다라마바${LINE_SEPARATOR}사아`;
    assert.deepEqual(pieces(set(text, composer), text), ["가나다라", `마바${LINE_SEPARATOR}`, "사아"]);
  });

  test(`${composer}: a modifier's forbidden break is avoided inside a word too`, () => {
    const seen = new Set();
    const pairs = {
      id: "pairs",
      breakPenalty(candidate, ctx) {
        seen.add(candidate.kind);
        return ctx.text.slice(ctx.startChar, candidate.char).length > 2 ? 10000 : 0;
      },
    };
    // The last three syllables fit, so they aren't split, forbidden or not.
    const text = "가나다라마바사";
    const lines = set(text, composer, { modifiers: { pairs } });
    assert.deepEqual(pieces(lines, text), ["가나", "다라", "마바사"]);
    assert.ok(seen.has("inside"));
  });

  test(`${composer}: a word breaks rather than leave a line over the tolerance`, () => {
    // Without the break, the first line's one space would take 35 more.
    const text = "가나다 라마바 사아자차카타파하";
    const lines = set(text, composer, { width: 100, modifiers: { justify } });
    assert.deepEqual(pieces(lines, text), ["가나다 라마바 사아자", "차카타파하"]);
    assert.equal(lines[0].break, "inside");
  });

  test(`${composer}: with a tolerance high enough, the word stays whole`, () => {
    const text = "가나다 라마바 사아자차카타파하";
    const lines = set(text, composer, { width: 100, modifiers: { justify }, tolerance: Infinity });
    assert.deepEqual(pieces(lines, text), ["가나다 라마바 ", "사아자차카타파하"]);
  });

  test(`${composer}: Line breaks (Korean) leaves at least two syllables after a break`, () => {
    const text = "가나다 라마바 사아자차,";
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify } }), text), ["가나다 라마바 사아자", "차,"]);
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify, "korean-breaks": koreanBreaks } }), text),
      ["가나다 라마바 사아", "자차,"]);
    const long = "가나다라마바사아자";
    assert.deepEqual(pieces(set(long, composer, { modifiers: { "korean-breaks": koreanBreaks } }), long), ["가나다라", "마바사", "아자"]);
  });

  test(`${composer}: Line breaks (Korean) leaves at least two syllables before a break`, () => {
    const text = "가나 다라 마바사 아자차카타파";
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify } }), text), ["가나 다라 마바사 아", "자차카타파"]);
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify, "korean-breaks": koreanBreaks } }), text),
      ["가나 다라 마바사 ", "아자차카타파"]);
  });

  test(`${composer}: Avoid runts counts a word's end after a break inside it as a word`, () => {
    const text = "가나 다라 마바 사아자차카,";
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify } }), text), ["가나 다라 마바 사아", "자차카,"]);
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify, "avoid-runts": avoidRunts } }), text),
      ["가나 다라 ", "마바 사아자차카,"]);
    // Every break leaves part of the one word: forbidden all, the lines are as without it.
    const long = "가나다라마바사아자차";
    assert.deepEqual(pieces(set(long, composer, { modifiers: { "avoid-runts": avoidRunts } }), long), ["가나다라", "마바사아", "자차"]);
  });

  test(`${composer}: Line breaks (Korean), Words only, keeps words that fit whole`, () => {
    const keepAll = { ...koreanBreaks, breakPenalty: (candidate, ctx) => koreanBreaks.breakPenalty(candidate, ctx, { breaks: "words" }) };
    const text = "가나다 라마바 사아자차카타파하";
    assert.deepEqual(pieces(set(text, composer, { width: 100, modifiers: { justify, "korean-breaks": keepAll } }), text),
      ["가나다 라마바 ", "사아자차카타파하"]);
    // A word too long for a line still breaks: nothing else fits.
    const long = "가나다라마바사아자차";
    assert.deepEqual(pieces(set(long, composer, { modifiers: { "korean-breaks": keepAll } }), long), ["가나다라", "마바사아", "자차"]);
  });

  test(`${composer}: a Latin word too long for a line breaks between letters only as a last resort`, () => {
    const text = "abcdefghij";
    const lines = set(text, composer);
    assert.deepEqual(pieces(lines, text), ["abcd", "efgh", "ij"]);
    assert.ok(lines.every((line) => !line.meta.overflow));
    assert.deepEqual(lines.map((line) => line.break), ["inside", "inside", "end"]);
  });
}

test("the paragraph composer may stretch a line rather than break a word, for the lines after it", () => {
  const text = "바다 나마 자카 타다사사 바하차 사다마라 카타파라,";
  const modifiers = { justify, "korean-breaks": koreanBreaks, "avoid-runts": avoidRunts };
  // Line by line, the first line breaks 타다사사, which fits within the
  // tolerance, and the line after it is left ragged, its spaces too few to fill it.
  assert.deepEqual(pieces(set(text, "single-line", { width: 100, modifiers }), text),
    ["바다 나마 자카 타다", "사사 바하차 ", "사다마라 카타파라,"]);
  assert.deepEqual(pieces(set(text, "paragraph", { width: 100, modifiers }), text),
    ["바다 나마 자카 ", "타다사사 바하차 사다", "마라 카타파라,"]);
});
}

testOf("the bundled Korean font sets the sample, composed or decomposed, at any weight", () => {
  const real = shaperOf(hb);
  const korean = real.loadFont(fs.readFileSync(new URL(`../${SAMPLES.korean.font}`, import.meta.url)), "Noto Serif KR");
  assert.deepEqual([korean.axes.wght.min, korean.axes.wght.max], [200, 900]);
  const shaped = (text, variations) => real.shape(
    { text, style: { font: korean, fontSize: 10 }, direction: "ltr", script: "Hang", language: "ko" }, variations,
  );
  const text = SAMPLES.korean.text.replaceAll("\n", " ");
  const composed = shaped(text);
  assert.ok(korean.covers(text));
  assert.ok(korean.covers(text.normalize("NFD")));
  assert.ok(composed.every((item) => item.gid !== 0), "no missing glyphs");
  assert.deepEqual(shaped(text.normalize("NFD")).map((item) => item.gid), composed.map((item) => item.gid));
  const [syllable] = "한";
  assert.notEqual(korean.glyphPath(shaped(syllable)[0].gid, { wght: 200 }), korean.glyphPath(shaped(syllable)[0].gid, { wght: 900 }));
});
