// Ruby (engine.js's RUBY, the Ruby modifier): a reading set small over or
// under its base, a group never broken, with a stand-in shaper: letters 10
// wide and 8 tall over 2 deep at size 10, spaces 5, one item per character.

import { test } from "node:test";
import assert from "node:assert/strict";
import bidiFactory from "bidi-js";
import { compose, createFrame, rubyOf } from "../src/engine.js";
import { bidiOf } from "../src/bidi.js";
import { caretMap } from "../demo/caret.js";
import ruby from "../modifiers/ruby.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000, glyphPath: () => "M0 0L1 1Z" };
const shape = (segment) => [...segment.text].map((char, k) => {
  const scale = segment.style.fontSize / 10;
  return {
    kind: "glyph", gid: char.charCodeAt(0), char: k, font, size: segment.style.fontSize, width: (char === " " ? 5 : 10) * scale,
    ascent: 8 * scale, descent: 2 * scale, isSpace: char === " ", x: 0,
  };
});
const bidi = bidiOf(bidiFactory());

function set(text, runs, { width = 1000, direction = "ltr" } = {}) {
  const story = { paragraphs: [{ text, runs, style: { font, fontSize: 10, leading: 12, direction } }] };
  return { story, result: compose(story, createFrame(0, 0, width, 1000), { shape, bidi, modifiers: { ruby } }) };
}
const rubyOn = (line) => line.items.filter((item) => item.ruby);
const xs = (items) => items.map((item) => Math.round(item.x * 100) / 100);

test("rubyOf: its settings checked; no text, no ruby", () => {
  assert.equal(rubyOf(null), null);
  assert.equal(rubyOf({ text: "  " }), null);
  assert.deepEqual(rubyOf({ text: "ab" }), {
    text: "ab", kind: "group", position: "over", size: 0.5, gap: 0, align: "center", spread: "1-2-1", overhang: "ruby", tracking: 0,
    font: null, variations: null, features: [], allCaps: false, smallCaps: null, horizontalScale: 1, language: null, paint: null,
  });
  assert.deepEqual(rubyOf({ text: "ab", kind: "?", position: "sideways", align: "?", spread: "?", overhang: "?", size: -1 }), rubyOf({ text: "ab" }));
});

test("ruby over its base: centered, above its ascent, the line taller for it", () => {
  const { result } = set("a xy b", [{ start: 2, end: 4, ruby: { text: "abcd" } }]);
  const [line] = result.lines;
  // Four letters at half size, 20 wide, over xy (15 to 35).
  assert.deepEqual(xs(rubyOn(line)), [15, 20, 25, 30]);
  // On the base's ascent (8), its own descent (1) under its baseline.
  assert.ok(rubyOn(line).every((item) => item.dy === 9 && item.char === -1));
  // Its top, 9 + 4, the line's ascent.
  assert.equal(line.ascent, 13);
  // Under, past the descent and the gap, the line deeper.
  const under = set("a xy b", [{ start: 2, end: 4, ruby: { text: "ab", position: "under", gap: 1 } }]).result.lines[0];
  assert.ok(rubyOn(under).every((item) => item.dy === -7));
  assert.equal(under.descent, 8);
  assert.equal(under.ascent, 8);
});

test("a base narrower than its ruby spread 1:2:1; a ruby narrower spread if asked", () => {
  // "x" under a ruby 20 wide: 5 on each side of it.
  const [line] = set("a x b", [{ start: 2, end: 3, ruby: { text: "abcd" } }]).result.lines;
  const x = line.items.find((item) => item.char === 2);
  assert.equal(x.width, 20);
  assert.equal(x.dx, 5);
  assert.equal(line.items.find((item) => item.char === 4).x, 40);
  // "ab" (10) over xy (20): 5 to share, half of each letter's on each side.
  const [spread] = set("a xy b", [{ start: 2, end: 4, ruby: { text: "ab", align: "1-2-1" } }]).result.lines;
  assert.deepEqual(xs(rubyOn(spread)), [17.5, 27.5]);
  const [centered] = set("a xy b", [{ start: 2, end: 4, ruby: { text: "ab" } }]).result.lines;
  assert.deepEqual(xs(rubyOn(centered)), [20, 25]);
});

test("a ruby group isn't broken across lines; text beside it may break", () => {
  const text = "aa bb xyzw cc";
  const { result } = set(text, [{ start: 6, end: 10, ruby: { text: "r" } }], { width: 60 });
  const lineOf = (char) => result.lines.findIndex((line) => line.items.some((item) => item.char === char));
  assert.equal(lineOf(6), lineOf(9));
  // Unruled, the same width breaks it (no hyphenation: inside it, by force).
  const plain = set("aa bb xyzwxyzw cc", [], { width: 60 }).result;
  assert.ok(plain.lines.length >= 2);
});

test("ruby in right-to-left text: over its base where bidi puts it, in its own direction", () => {
  const text = "سس ab سس";
  // Latin ruby over the Arabic word at the start (drawn at the right).
  const { result } = set(text, [{ start: 0, end: 2, ruby: { text: "xy" } }], { direction: "rtl" });
  const [line] = result.lines;
  const base = line.items.filter((item) => item.char === 0 || item.char === 1);
  const left = Math.min(...base.map((item) => item.x));
  const right = Math.max(...base.map((item) => item.x + item.width));
  const glyphs = rubyOn(line);
  // xy left to right, centered over the base.
  assert.ok(glyphs[0].x < glyphs[1].x);
  assert.equal(glyphs[0].x - left, right - (glyphs[1].x + glyphs[1].width));
  // Arabic ruby over the Latin word: right to left, its first letter on the right.
  const arabic = set("ab cd", [{ start: 0, end: 2, ruby: { text: "سش" } }]).result.lines[0];
  const [first, second] = rubyOn(arabic);
  assert.ok(first.x > second.x);
});

test("the caret passes ruby by: not the text's", () => {
  const { story, result } = set("a xy b", [{ start: 2, end: 4, ruby: { text: "abcd" } }]);
  const [line] = caretMap(result, story);
  assert.deepEqual(line.items.map((item) => item.c), [0, 1, 2, 3, 4, 5]);
});

test("the Ruby modifier: its params as the run's ruby, on each range", () => {
  const params = {
    text: "かな", kind: "mono", position: "under", size: 40, gap: 2, align: "1-2-1", spread: "sides", overhang: "none", tracking: 50,
    colored: true, color: "#ff0000", ranges: [{ start: 2, end: 4 }],
  };
  const runs = ruby.styleRuns([{ start: 0, end: 6 }], { text: "a xy b" }, params);
  const run = runs.find((each) => each.start === 2);
  assert.deepEqual(run.ruby, {
    text: "かな", kind: "mono", position: "under", size: 0.4, gap: 2, align: "1-2-1", spread: "sides", overhang: "none", tracking: 50,
    paint: { fill: "#ff0000" },
  });
  assert.equal(runs.find((each) => each.start === 0).ruby, undefined);
  // No text, nothing.
  assert.deepEqual(ruby.styleRuns([{ start: 0, end: 6 }], { text: "a xy b" }, { ...params, text: " " }), [{ start: 0, end: 6 }]);
  // Drawn in its color.
  const [line] = set("a xy b", [{ start: 2, end: 4, modifiers: [{ id: "ruby", params: { ...params, ranges: undefined } }] }]).result.lines;
  assert.ok(rubyOn(line).every((item) => item.paint?.fill === "#ff0000"));
});

test("mono ruby: a reading over each character, a line free to break between them", () => {
  const [line] = set("人類", [{ start: 0, end: 2, ruby: { text: "ab cd", kind: "mono" } }]).result.lines;
  // Each reading (10 wide) over its own character.
  assert.deepEqual(xs(rubyOn(line)), [0, 5, 10, 15]);
  assert.deepEqual(line.items.filter((item) => item.char >= 0).map((item) => item.rubyGroup), [0, 1]);
  // "xy zw" too wide for its line: mono ruby breaks at its space; group
  // ruby doesn't (only by force, inside a word).
  const lineOf = (kind, text, char) => set("xy zw", [{ start: 0, end: 5, ruby: { text, kind } }], { width: 40 }).result.lines
    .findIndex((line) => line.items.some((item) => item.char === char));
  assert.notEqual(lineOf("mono", "a b c d", 1), lineOf("mono", "a b c d", 3));
  assert.equal(lineOf("group", "ab", 1), lineOf("group", "ab", 3));
  // Readings and characters not matching in number: one group.
  const [fallback] = set("xyz", [{ start: 0, end: 3, ruby: { text: "a b", kind: "mono" } }]).result.lines;
  assert.deepEqual(fallback.items.filter((item) => item.char >= 0).map((item) => item.rubyGroup), [0, 0, 0]);
});

test("a base under a wider ruby spaced by its spread", () => {
  // xy (20) under a ruby 40 wide: 20 to place.
  const base = (spread) => {
    const [line] = set("a xy b", [{ start: 2, end: 4, ruby: { text: "abcdefgh", spread } }]).result.lines;
    return [2, 3].map((char) => {
      const item = line.items.find((each) => each.char === char);
      return [Math.round((item.dx ?? 0) * 100) / 100, Math.round(item.width * 100) / 100];
    });
  };
  assert.deepEqual(base("1-2-1"), [[5, 20], [5, 20]]);
  assert.deepEqual(base("1-1-1"), [[6.67, 20], [3.33, 20]]);
  assert.deepEqual(base("justify"), [[0, 20], [10, 20]]);
  assert.deepEqual(base("sides"), [[10, 20], [0, 20]]);
  assert.deepEqual(base("none"), [[0, 10], [0, 10]]);
  // Not spaced, the ruby reaches past it on both sides.
  const [line] = set("a xy b", [{ start: 2, end: 4, ruby: { text: "abcdefgh", spread: "none" } }]).result.lines;
  assert.equal(rubyOn(line)[0].x, 5);
});

test("a ruby over a wider base set by its align", () => {
  // "ab" (10) over xyzw (40, from 15).
  const over = (align, text = "ab") => xs(rubyOn(set("a xyzw b", [{ start: 2, end: 6, ruby: { text, align } }]).result.lines[0]));
  assert.deepEqual(over("start"), [15, 20]);
  assert.deepEqual(over("end"), [45, 50]);
  assert.deepEqual(over("justify"), [15, 50]);
  assert.deepEqual(over("1-1-1"), [25, 40]);
  // Right to left, its start on the right.
  assert.deepEqual(over("start", "سش"), [50, 45]);
});

test("ruby reaches over kana beside its base, by its overhang, not over kanji", () => {
  // 人 between two kana, a ruby 20 wide over it (10): 5 over each.
  const [line] = set("あ人い", [{ start: 1, end: 2, ruby: { text: "abcd" } }]).result.lines;
  assert.equal(line.items.find((item) => item.char === 1).width, 10);
  assert.deepEqual(xs(rubyOn(line)), [5, 10, 15, 20]);
  // No overhang: the base spaced to the ruby's width.
  const [none] = set("あ人い", [{ start: 1, end: 2, ruby: { text: "abcd", overhang: "none" } }]).result.lines;
  assert.equal(none.items.find((item) => item.char === 1).width, 20);
  assert.deepEqual(xs(rubyOn(none)), [10, 15, 20, 25]);
  // Kanji before it: only over the kana after, the rest spaced.
  const [kanji] = set("漢人い", [{ start: 1, end: 2, ruby: { text: "abcd" } }]).result.lines;
  assert.equal(kanji.items.find((item) => item.char === 1).width, 15);
  assert.deepEqual(xs(rubyOn(kanji)), [10, 15, 20, 25]);
  // No limit: as far as the kana goes (10), where one ruby character (5) spaces it.
  const width = (overhang) => set("あ人い", [{ start: 1, end: 2, ruby: { text: "abcdef", overhang } }]).result.lines[0]
    .items.find((item) => item.char === 1).width;
  assert.equal(width("any"), 10);
  assert.equal(width("ruby"), 20);
  // A kana between two bases: half as far over it, so their rubies don't meet.
  const [shared] = set("人の人", [{ start: 0, end: 1, ruby: { text: "abcd" } }, { start: 2, end: 3, ruby: { text: "efgh" } }]).result.lines;
  // Each 2.5 over the の (5, halved), the rest spaced: の from 17.5 to 27.5.
  assert.deepEqual(xs(rubyOn(shared)), [0, 5, 10, 15, 25, 30, 35, 40]);
});

test("a right-to-left base spaced: a mark stays on its letter", () => {
  // ة two glyphs, a letter and a mark after it with no width.
  const marked = (segment) => shape(segment).flatMap((item, k) => (segment.text[k] === "ة"
    ? [item, { ...item, gid: 1, width: 0, dx: 2 }] : [item]));
  const draw = (runs) => {
    const story = { paragraphs: [{ text: "سة", runs, style: { font, fontSize: 10, leading: 12, direction: "rtl" } }] };
    const [line] = compose(story, createFrame(0, 0, 1000, 1000), { shape: marked, bidi, modifiers: { ruby } }).lines;
    const [letter, mark] = line.items.filter((item) => item.char === 1);
    return mark.x + mark.dx - (letter.x + (letter.dx ?? 0));
  };
  for (const spread of ["1-2-1", "sides", "justify"]) {
    assert.equal(draw([{ start: 0, end: 2, ruby: { text: "abcdefgh", spread } }]), draw([]), spread);
  }
});

test("a run's font by name, from the paragraph style's fonts; a ruby's own font, else one that has its letters", () => {
  const fonted = (segment) => shape(segment).map((item) => ({ ...item, font: segment.style.font }));
  const other = { ...font, name: "other" };
  const latin = { ...font, name: "latin", covers: (text) => /^[a-z ]*$/u.test(text) };
  const draw = (runs) => {
    const story = { paragraphs: [{ text: "a xy b", runs, style: { font, fontSize: 10, leading: 12, fonts: { other, latin } } }] };
    return compose(story, createFrame(0, 0, 1000, 1000), { shape: fonted, bidi, modifiers: { ruby } }).lines[0];
  };
  const line = draw([{ start: 0, end: 1, font: "other" }, { start: 5, end: 6, font: "missing" }, { start: 2, end: 4, ruby: { text: "ab", font: "other" } }]);
  assert.equal(line.items.find((item) => item.char === 0).font, other);
  assert.equal(line.items.find((item) => item.char === 2).font, font);
  // A name it hasn't: the paragraph's font.
  assert.equal(line.items.find((item) => item.char === 5).font, font);
  assert.ok(rubyOn(line).every((item) => item.font === other));
  // A font without the ruby's letters: its base's.
  assert.ok(rubyOn(draw([{ start: 2, end: 4, ruby: { text: "かな", font: "latin" } }])).every((item) => item.font === font));
  assert.ok(rubyOn(draw([{ start: 2, end: 4, ruby: { text: "ab", font: "latin" } }])).every((item) => item.font === latin));
});

test("the Ruby modifier's character style: its font, weight, features and paint, its own color over it", () => {
  const look = { font: "fonts/EBGaramond.ttf", variations: { wght: 700 }, features: ["smcp"], tracking: 30, paint: { fill: "#0000ff", skew: 10 } };
  const params = { text: "ab", style: look, colored: false, color: "#ff0000", ranges: [{ start: 0, end: 2 }] };
  const [run] = ruby.styleRuns([{ start: 0, end: 2 }], { text: "xy" }, params);
  assert.deepEqual([run.ruby.font, run.ruby.variations, run.ruby.features, run.ruby.paint, run.ruby.tracking],
    ["fonts/EBGaramond.ttf", { wght: 700 }, ["smcp"], { fill: "#0000ff", skew: 10 }, 30]);
  // Its small caps, all caps, horizontal scale and language too.
  const caps = ruby.styleRuns([{ start: 0, end: 2 }], { text: "xy" }, { ...params, style: { smallCaps: "faux", allCaps: true, horizontalScale: 0.8, language: "ja" } })[0].ruby;
  assert.deepEqual([caps.smallCaps, caps.allCaps, caps.horizontalScale, caps.language], ["faux", true, 0.8, "ja"]);
  assert.deepEqual(ruby.styleRuns([{ start: 0, end: 2 }], { text: "xy" }, { ...params, colored: true })[0].ruby.paint, { fill: "#ff0000", skew: 10 });
  // None: none of them.
  assert.equal(ruby.styleRuns([{ start: 0, end: 2 }], { text: "xy" }, { ...params, style: null })[0].ruby.font, undefined);
});

test("ruby in small caps or all caps, scaled: shaped so, as a run would be", () => {
  const draw = (extra) => rubyOn(set("a xy b", [{ start: 2, end: 4, ruby: { text: "ab", ...extra } }]).result.lines[0]);
  const plain = draw({});
  // Faux small caps: capitals at 70% of the ruby's size.
  assert.ok(draw({ smallCaps: "faux" }).every((item, k) => item.size < plain[k].size));
  // All caps: capitals.
  assert.deepEqual(draw({ allCaps: true }).map((item) => item.gid), ["A", "B"].map((char) => char.charCodeAt(0)));
  // Horizontal scale: narrower.
  assert.ok(draw({ horizontalScale: 0.5 }).every((item, k) => item.width === plain[k].width / 2));
});
