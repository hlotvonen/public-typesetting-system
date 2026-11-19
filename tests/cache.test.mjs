// options.cache (plan-performance.md 5.4): shaping, break candidates and the
// fast path's arrays kept between composes. Lines must come out as without
// it, and only what a change touches is made again.

import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import * as hb from "harfbuzzjs";
import bidiFactory from "bidi-js";
import { compose, createFrame, ellipse } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { createHyphenator } from "../src/hyphenator.js";
import { bidiOf } from "../src/bidi.js";
import modifierList from "../modifiers/index.js";
import { SAMPLES } from "../demo/samples.js";

const { loadFont, shape } = shaperOf(hb);
const bidi = bidiOf(bidiFactory());

const root = new URL("../", import.meta.url);
const read = (path) => fs.readFileSync(new URL(path, root));
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const garamond = loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond");
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const hyphenate = createHyphenator(read("hyphenation/hyph-en-us.pat.txt").toString(), read("hyphenation/hyph-en-us.hyp.txt").toString());

// The shaper, counting the paragraph text it shapes (not single characters:
// hyphens, spaces and tatweels are shaped on each compose; nor a word's last
// letters with a hyphen, shaped with its break candidates).
let shaped = 0;
const counting = (segment, variations) => {
  if (segment.text.length > 1 && !segment.text.endsWith("-")) shaped++;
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
    { ...englishStyle, modifiers: [M("justify"), M("align-center")] },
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

// Composed paragraphs kept: a paragraph is reused if all that composing it
// reads is as it was, and the lines come out as without the cache.
const whole = (lines) => JSON.stringify(lines, (key, value) => (key === "font" ? value.name : value));
const story = (texts, style, frame = createFrame(0, 0, 220, 2000)) => ({ texts, style, frame });
const setStory = ({ texts, style, frame }, cache, stats, modifiers = registry) =>
  compose(storyOf(texts, style), frame, { shape, hyphenate, bidi, modifiers, cache, stats }).lines;
const reusedIn = (given, cache, modifiers = registry, counts = {}) => {
  const stats = {};
  const lines = setStory(given, cache, stats, modifiers);
  assert.equal(whole(lines), whole(setStory(given, undefined, undefined, modifiers)), "as without the cache");
  Object.assign(counts, stats);
  return stats.reused;
};

test("an unchanged story: every paragraph reused, in a new frame of the same size too", () => {
  const cache = {};
  const given = story(english, englishStyle);
  assert.equal(reusedIn(given, cache), 0);
  assert.equal(reusedIn(given, cache), english.length);
  assert.equal(reusedIn({ ...given, frame: createFrame(0, 0, 220, 2000) }, cache), english.length);
  assert.equal(reusedIn({ ...given, frame: createFrame(0, 0, 221, 2000) }, cache), 0, "a wider frame");
  assert.equal(reusedIn({ ...given, style: { ...englishStyle, tolerance: 300 } }, cache), 0, "another tolerance");
  assert.equal(reusedIn({ ...given, style: { ...englishStyle, modifiers: [M("justify", { lastLine: true })] } }, cache), 0, "other params");
});

test("an edit: the paragraphs before it reused, but the one just before, which sees its text; after it, moved if it doesn't end where it did", () => {
  const cache = {};
  reusedIn(story(english, englishStyle), cache);
  const sameLines = [...english];
  sameLines[1] = sameLines[1].replace("the spleen", "teh spleen"); // letters swapped: the same lines
  assert.notEqual(sameLines[1], english[1]);
  const kept = setStory(story(english, englishStyle));
  const edited = setStory(story(sameLines, englishStyle));
  const after = (lines) => whole(lines.filter((line) => line.paragraph > 1));
  assert.equal(after(edited), after(kept), "the edit didn't move what follows it");
  assert.equal(reusedIn(story(sameLines, englishStyle), cache), english.length - 2);

  const longer = [...sameLines];
  longer[1] = `${longer[1]} And then some more words, to make another line or two.`;
  const stats = {};
  assert.equal(reusedIn(story(longer, englishStyle), cache, registry, stats), english.length - 2, "the paragraphs after it start lower");
  assert.equal(stats.moved, english.length - 2);
});

test("the story's state: a paragraph after one that ends with another state is set again", () => {
  const style = { ...englishStyle, modifiers: [M("alternate-left-right-rag", { count: "story" })] };
  const cache = {};
  reusedIn(story(english, style), cache);
  assert.equal(reusedIn(story(english, style), cache), english.length);
  // The first paragraph longer: the others start lower, and by an odd
  // number of lines, alternate the other way round.
  const linesOf = (texts) => setStory(story(texts, style)).filter((line) => line.paragraph === 0).length;
  const added = [1, 2, 3, 4, 5, 6].map((n) => " And then some more words, to make another line.".repeat(n))
    .map((more) => [`${english[0]}${more}`, ...english.slice(1)])
    .map((texts) => ({ texts, lines: linesOf(texts) - linesOf(english) }));
  const odd = added.find(({ lines }) => lines % 2 === 1);
  const even = added.find(({ lines }) => lines > 0 && lines % 2 === 0);
  assert.ok(odd && even, JSON.stringify(added.map(({ lines }) => lines)));
  assert.equal(reusedIn(story(odd.texts, style), cache), 0, "alternating the other way round");
  reusedIn(story(english, style), cache);
  assert.equal(reusedIn(story(even.texts, style), cache), english.length - 1, "alternating as before, lower");
});

test("a modifier loaded again is a new modifier: paragraphs it sets aren't reused", () => {
  const cache = {};
  const given = story(english, { ...englishStyle, modifiers: [M("align-center")] });
  setStory(given, cache);
  const stats = {};
  setStory(given, cache, stats, { ...registry, "align-center": { ...registry["align-center"] } });
  assert.equal(stats.reused, 0);
});

test("lines the caller changes don't change those it gets next time", () => {
  const cache = {};
  const given = story(english, { ...englishStyle, modifiers: [M("justify"), M("shift-paragraph-ends")] });
  const first = setStory(given, cache);
  const before = whole(first);
  for (const line of first) {
    line.baseline += 100;
    line.span.x0 = -1;
    line.meta.changed = true;
    line.items[0].x = -1;
    line.pins.length = 0;
  }
  assert.equal(whole(setStory(given, cache)), before);
});

test("what hooks see of the story: a paragraph is set again when the state before it or the next paragraph's text changes", () => {
  // Aligns right after a paragraph with "teh" in it, and centers before one.
  const peek = {
    id: "peek",
    align: (line, ctx) => (ctx.nextText?.includes("teh") ? 0.5 : ctx.state.teh ? 1 : 0),
    paragraphEnd: (lines, ctx) => ({ teh: ctx.text.includes("teh") }),
  };
  const style = { ...englishStyle, modifiers: [M("peek")] };
  const modifiers = { ...registry, peek };
  const reused = (texts, cache) => {
    const stats = {};
    const lines = setStory(story(texts, style), cache, stats, modifiers);
    assert.equal(whole(lines), whole(setStory(story(texts, style), undefined, undefined, modifiers)));
    return { stats, lines };
  };
  const cache = {};
  reused(english, cache);
  const edited = [...english];
  edited[1] = edited[1].replace("the spleen", "teh spleen");
  const { stats } = reused(edited, cache);
  assert.equal(stats.reused, english.length - 3, "the edited one, the one before (next text) and the one after (state)");
});

test("right to left and left to right paragraphs in turn: reused where they start as before", () => {
  const arabic = SAMPLES.arabic.text.split("\n");
  const rtl = { font: naskh, fontSize: 12, leading: 18, direction: "rtl", composer: "paragraph", modifiers: [M("kashida", { max: 1 }), M("justify")] };
  const paragraphs = [[arabic[0], rtl], [english[0], englishStyle], [arabic[1], rtl], [english[1], englishStyle]];
  const given = { paragraphs: paragraphs.map(([text, style]) => ({ text, style })) };
  const frame = createFrame(10, 10, 260, 2000, { wraps: [{ points: ellipse(140, 120, 50, 40), offset: 4 }] });
  const set = (cache, stats) => compose(given, frame, { shape, hyphenate, bidi, modifiers: registry, cache, stats }).lines;
  const cache = {};
  set(cache);
  const stats = {};
  assert.equal(whole(set(cache, stats)), whole(set()));
  assert.equal(stats.reused, paragraphs.length);
});

// Paragraphs that only moved, in a frame without wraps: their lines moved, if
// no hook reads a line's baseline.
const longerFirst = [`${english[0]} And then some more words, to make another line or two.`, ...english.slice(1)];
const moves = (style, modifiers = registry, frame = undefined) => {
  const cache = {};
  reusedIn(story(english, style, frame), cache, modifiers);
  const stats = {};
  reusedIn(story(longerFirst, style, frame), cache, modifiers, stats);
  return stats.moved;
};

test("a hook that reads or sets a line's baseline: its paragraphs set again where they moved to", () => {
  const where = (hook) => ({ id: "where", [hook]: (subject) => {
    const line = Array.isArray(subject) ? subject[0] : subject;
    const y = line.baseline;
    if (hook === "align") return y > 100 ? 0.5 : 0;
    if (hook === "paragraphEnd") return { y };
    if (hook === "pins") return [];
    if (hook === "rag") return {};
    line.meta.y = y;
    return hook === "lineEnd" ? {} : undefined;
  } });
  // Light lines (pins, rag) as lines are tried; align as the chosen ones are
  // set; lineEnd on the general path.
  for (const hook of ["pins", "rag", "align", "lineEnd", "placeLine", "paragraphEnd"]) {
    const modifiers = { ...registry, where: where(hook) };
    assert.equal(moves({ ...englishStyle, modifiers: [M("justify"), M("where")] }, modifiers), 0, hook);
  }
  const looks = { id: "looks", placeLine: (line) => { line.meta.words = line.items.length; } };
  assert.equal(moves({ ...englishStyle, modifiers: [M("justify"), M("looks")] }, { ...registry, looks }), english.length - 1, "only the items");
});

test("moved by firstBaseline: the lines go where the paragraph starts", () => {
  const lower = { id: "lower", firstBaseline: (baseline) => baseline + 6 };
  assert.equal(moves({ ...englishStyle, modifiers: [M("justify"), M("lower")] }, { ...registry, lower }), english.length - 1);
  // Not above 200: the lines are as without the cache (moves).
  const floor = { id: "floor", firstBaseline: (baseline) => Math.max(baseline, 200) };
  moves({ ...englishStyle, modifiers: [M("justify"), M("floor")] }, { ...registry, floor });
});

test("not moved: around a wrap, at the story's start, over the frame's end; run-in", () => {
  const wrapped = createFrame(0, 0, 220, 2000, { wraps: [{ points: ellipse(110, 600, 40, 30), offset: 4 }] });
  assert.equal(moves(englishStyle, registry, wrapped), 0, "a wrap");
  // A frame ending in the third paragraph: the lines are as without the
  // cache, overset or not.
  const lines = setStory(story(english, englishStyle));
  const [third] = lines.filter((line) => line.paragraph === 2);
  const short = createFrame(0, 0, 220, third.baseline + third.descent + 1);
  assert.ok(moves(englishStyle, registry, short) < english.length - 1);
  moves({ ...englishStyle, leading: "auto" });
  moves({ ...englishStyle, modifiers: [M("justify"), M("run-in-paragraphs")] });
});

test("a new paragraph: those after it reused, at their new index, unless a hook reads it", () => {
  const inserted = [english[0], "", ...english.slice(1)];
  const counts = (style, modifiers = registry) => {
    const cache = {};
    reusedIn(story(english, style), cache, modifiers);
    const stats = {};
    reusedIn(story(inserted, style), cache, modifiers, stats);
    return stats;
  };
  const plain = counts(englishStyle);
  assert.equal(plain.reused, english.length - 1, "all but the one before it, which sees the new one's text");
  assert.equal(plain.moved, english.length - 1);
  // Aligned by the paragraph's index: in the context, on the line, as it's
  // evaluated and as it's placed.
  const odd = { id: "odd", align: (line, ctx) => (ctx.paragraphIndex % 2 ? 1 : 0) };
  const shifted = { id: "shifted", placeLine: (line) => { line.meta.index = line.paragraph; } };
  const marked = { id: "marked", paragraphEnd: (lines) => ({ seen: lines[0].paragraph >= 0 }) }; // read, but the same for any
  const pinned = { id: "pinned", pins: (line) => { void line.paragraph; return []; } };
  for (const hook of [odd, shifted, marked, pinned]) {
    const stats = counts({ ...englishStyle, modifiers: [M("justify"), M(hook.id)] }, { ...registry, [hook.id]: hook });
    assert.equal(stats.reused, 0, hook.id);
  }
});

test("no built-in modifier changes the paragraph's items, which tried lines share", () => {
  const cache = {};
  const items = () => whole([...cache.entries].filter(([key]) => key.startsWith("items|")));
  setStory(story(english, englishStyle), cache);
  const before = items();
  for (const modifier of modifierList) {
    // Kept in the cache by setting the same paragraphs, each with the modifier.
    const style = { ...englishStyle, modifiers: [M("justify"), M(modifier.id)] };
    compose(storyOf(english, style), createFrame(0, 0, 220, 2000), { shape, hyphenate, bidi, modifiers: registry, cache, fast: false });
    if (["cascading-word-sizes", "size-justify", "paragraph-direction"].includes(modifier.id)) setStory(story(english, englishStyle), cache);
    assert.equal(items(), before, modifier.id);
  }
});

test("meta a hook fills with what can't be cloned: kept and copied with the cache", () => {
  const noting = { id: "noting", placeLine(line) { line.meta.first = line.items[0]; } };
  const story = storyOf(english.slice(0, 2), { ...englishStyle, modifiers: [M("justify"), M("noting")] });
  const cache = {};
  const modifiers = { ...registry, noting };
  const first = compose(story, createFrame(0, 0, 220, 2000), { shape, hyphenate, bidi, modifiers, cache }).lines;
  const again = compose(story, createFrame(0, 0, 220, 2000), { shape, hyphenate, bidi, modifiers, cache }).lines;
  assert.equal(again.length, first.length);
  assert.ok(again.every((line, k) => line.meta.first === first[k].meta.first), "what can't be cloned is shared");
});

test("moved paragraphs: their baselines exactly as set there afresh", () => {
  // Cascade gives lines of other heights, so moved baselines are sums of
  // other leadings.
  const style = { ...englishStyle, modifiers: [M("cascading-word-sizes"), M("justify")] };
  const texts = english.slice(0, 4);
  const cache = {};
  set(storyOf(texts, style), cache);
  for (const top of ["A short one.", "Another short paragraph, of a line or two, at the top of the story."]) {
    const moved = [top, ...texts];
    const stats = {};
    assert.deepEqual(set(storyOf(moved, style), cache, stats), set(storyOf(moved, style), {}));
    assert.ok(stats.moved > 0);
  }
});
