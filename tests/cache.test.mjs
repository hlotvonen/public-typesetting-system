// options.cache (plan-performance.md 5.4): shaping, break candidates and the
// fast path's arrays kept between composes. Lines must come out as without
// it, and only what a change touches is made again.

import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import { compose, createFrame } from "../engine.js";
import { loadFont, shape } from "../shaper.js";
import { createHyphenator } from "../hyphenator.js";
import { bidi } from "../bidi.js";
import modifierList from "../modifiers/index.js";
import { SAMPLES } from "../samples.js";

const root = new URL("../", import.meta.url);
const read = (path) => fs.readFileSync(new URL(path, root));
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const garamond = loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond");
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const hyphenate = createHyphenator(read("hyphenation/hyph-en-us.pat.txt").toString(), read("hyphenation/hyph-en-us.hyp.txt").toString());

// The shaper, counting the paragraph text it shapes (not single characters:
// hyphens, spaces and tatweels are shaped on each compose).
let shaped = 0;
const counting = (segment, variations) => {
  if (segment.text.length > 1) shaped++;
  return shape(segment, variations);
};

const M = (id, params = {}) => ({ id, enabled: true, params });
const storyOf = (texts, style) => ({ paragraphs: texts.map((text) => ({ text, style })) });
const english = SAMPLES.english.text.split("\n").filter(Boolean);
const englishStyle = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify")], hyphenation: { enabled: true } };
const describe = (lines) => lines.map((line) => ({
  paragraph: line.paragraph, end: line.end, baseline: line.baseline, xs: line.items.map((item) => item.x), meta: line.meta,
}));
const set = (story, cache, stats) => describe(compose(story, createFrame(0, 0, 220, 2000),
  { shape: counting, hyphenate, bidi, modifiers: registry, cache, stats }).lines);

test("composed again with the cache: the same lines, nothing shaped again", () => {
  const story = storyOf(english, englishStyle);
  const cache = {};
  const first = set(story, cache);
  shaped = 0;
  const stats = {};
  assert.deepEqual(set(story, cache, stats), first);
  assert.deepEqual(set(story), first, "as without a cache");
  assert.equal(shaped, english.length, "only the composes without the cache shaped");
  assert.ok(stats.cached >= 4 * english.length);
});

test("a spacing or modifier change keeps the shaping; the lines are as without a cache", () => {
  const cache = {};
  set(storyOf(english, englishStyle), cache);
  for (const style of [
    { ...englishStyle, wordSpacing: { min: 0.7, desired: 1, max: 2 } },
    { ...englishStyle, modifiers: [M("justify"), M("center")] },
    { ...englishStyle, modifiers: [M("semi-justify")] },
    { ...englishStyle, composer: "single-line" },
    { ...englishStyle, hyphenation: { enabled: false } },
  ]) {
    shaped = 0;
    const lines = set(storyOf(english, style), cache);
    assert.equal(shaped, 0, JSON.stringify(style.modifiers));
    assert.deepEqual(lines, set(storyOf(english, style)));
  }
});

test("a changed paragraph is shaped again, the others aren't", () => {
  const cache = {};
  set(storyOf(english, englishStyle), cache);
  const edited = [...english];
  edited[1] = `${edited[1]} And then some.`;
  shaped = 0;
  const lines = set(storyOf(edited, englishStyle), cache);
  assert.equal(shaped, 1);
  assert.deepEqual(lines, set(storyOf(edited, englishStyle)));
});

test("a change to what shaping reads shapes again: the font, the size, the direction", () => {
  const arabic = SAMPLES.arabic.text.split("\n");
  const style = { font: naskh, fontSize: 12, leading: 18, direction: "rtl", composer: "paragraph", modifiers: [M("justify")], kashida: { enabled: true } };
  const cache = {};
  set(storyOf(arabic, style), cache);
  for (const changed of [{ ...style, fontSize: 13 }, { ...style, direction: "ltr" }, { ...style, font: garamond, fallbackFonts: [naskh] }]) {
    shaped = 0;
    const lines = set(storyOf(arabic, changed), cache);
    assert.ok(shaped >= arabic.length, JSON.stringify({ ...changed, font: changed.font.name, fallbackFonts: undefined }));
    assert.deepEqual(lines, set(storyOf(arabic, changed)));
  }
});

test("what a compose didn't use is dropped", () => {
  const cache = {};
  set(storyOf(english, englishStyle), cache);
  const full = cache.entries.size;
  set(storyOf(english.slice(0, 1), englishStyle), cache);
  assert.ok(cache.entries.size < full / 2, `${cache.entries.size} of ${full}`);
});
