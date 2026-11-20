// The fast path (fast.js, plan-performance.md 5.1, 5.8) against the solver:
// 200 random paragraphs, each composed with options.checkFast, which
// evaluates every line both ways, from the paragraph's totals and built, and
// throws if their cost, fitness, feasibility, dropped pins or height differ.
// Random text from the samples, widths, spacing ranges, glyph scaling, the
// width axis, kashida, hyphenation, indents and wraps, on both composers,
// with stacks of the built-in modifiers.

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
const noto = loadFont(read("fonts/NotoSerif-wdth-wght.ttf"), "Noto Serif");
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const hyphenate = createHyphenator(read("hyphenation/hyph-en-us.pat.txt").toString(), read("hyphenation/hyph-en-us.hyp.txt").toString());

const M = (id, params = {}) => ({ id, enabled: true, params });

// Mulberry32: the same paragraphs every run.
function random(seed) {
  return () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const words = {
  // With French punctuation set apart, for French punctuation spacing.
  latin: [...SAMPLES.english.text.split(/\s+/).filter(Boolean), "?", "!", ":", ";", "«", "»", "oui?!", "«non»", "10:30", "dit:",
    "M.A.", "25.3.2023", "100%", "10000", "1", "000", "kg", "sanan—ja", "—",
    "3x4", "1−1=2", "×", "−", "1:1", "16:9", "–", "-lennolle"],
  arabic: SAMPLES.arabic.text.split(/\s+/).filter(Boolean),
};

const stacks = [
  [],
  [M("justify")],
  [M("justify", { lastLine: true })],
  [M("justify", { kashida: 2 })],
  [M("align-center")],
  [M("justify"), M("align-center")],
  [M("justify"), M("bind-short-words")],
  [M("justify"), M("avoid-runts")],
  [M("semi-justify"), M("avoid-runts", { minWords: 3, minChars: 12 })],
  [M("semi-justify")],
  [M("semi-justify", { lastLine: true }), M("align-center")],
  [M("alternate-left-right-rag")],
  [M("short-last-line-to-end"), M("justify")],
  [M("short-last-line-to-end", { shorter: 80 }), M("align-center")],
  [M("justify"), M("center-on-word-space")],
  [M("center-on-word-space", { position: 30 })],
  [M("justify", { lastLine: true }), M("center-on-word-space", { position: 70 }), M("bind-short-words")],
  [M("semi-justify"), M("center-on-word-space")],
  [M("justify"), M("center-on-letter")],
  [M("center-on-letter", { letter: "E", matchCase: true, position: 40 })],
  [M("justify", { kashida: 2 }), M("center-on-letter", { letter: "\u0644" })], // lam, which kashida may stretch before
  [M("tex-justify")],
  [M("tex-justify", { frenchSpacing: true }), M("align-center")],
  [M("stretch-sentence-spaces")],
  [M("stretch-sentence-spaces", { fallback: "justify" })],
  [M("soft-justify")],
  [M("soft-justify", { lastLine: true, zone: 12 }), M("align-center")],
  [M("soft-justify"), M("center-on-word-space")],
  [M("alternate-justified-rag")],
  [M("rag-shaper")],
  [M("soft-justify"), M("rag-shaper", { form: "round", shape: 100, lastLine: true })],
  [M("rag-pattern")],
  [M("soft-justify", { zone: 3 }), M("rag-pattern", { pattern: "0 18 6", strength: 100 })],
  [M("alternate-left-right-rag"), M("rag-pattern")],
  [M("relative-indent"), M("justify")],
  [M("hanging-indent"), M("justify")],
  [M("hanging-indent", { indent: -24, after: -2 })],
  [M("paragraph-shape", { widths: "100%, 80%, 120", position: "center" }), M("justify")],
  [M("balance-ragged-lines")],
  [M("justify"), M("bind-patterns")],
  [M("french-spacing"), M("justify")],
  [M("tex-justify"), M("french-spacing", { thin: 0.25, guillemets: false })],
  [M("french-spacing", { missing: false }), M("justify")],
  [M("spacing-patterns"), M("justify")],
  [M("spacing-patterns", { digits: "4", pattern: "(?<=\\p{L})(?=\\p{N})" }), M("french-spacing"), M("tex-justify")],
];

function paragraphFor(seed) {
  const r = random(seed);
  const pick = (list) => list[Math.floor(r() * list.length)];
  const between = (a, b) => a + r() * (b - a);
  const arabic = r() < 0.4;
  const font = arabic ? naskh : r() < 0.3 ? noto : garamond;
  // Words, with now and then a double space, a dash between two words or a
  // run of spaces at the start.
  const count = 5 + Math.floor(r() * 120);
  let text = r() < 0.05 ? "  " : "";
  for (let k = 0; k < count; k++) {
    text += pick(arabic ? words.arabic : words.latin);
    if (k + 1 < count) text += r() < 0.05 ? "  " : r() < 0.04 && !arabic ? "-" : " ";
  }
  const desired = r() < 0.8 ? 1 : between(0.6, 1.2);
  const style = {
    font, fontSize: pick([9, 10, 12, 14]), leading: pick(["auto", 15, 18]),
    direction: arabic ? "rtl" : "ltr", language: arabic ? "ar" : "en",
    composer: r() < 0.6 ? "paragraph" : "single-line",
    tolerance: pick([100, 200, 1000]),
    modifiers: pick(stacks),
    wordSpacing: { min: desired * between(0.5, 1), desired, max: desired * between(1, 3) },
    hyphenation: { enabled: !arabic && r() < 0.6, minWord: pick([3, 5]) },
    indents: r() < 0.3 ? { left: between(0, 20), right: between(0, 20), firstLine: between(-10, 20) } : {},
  };
  if (r() < 0.5) {
    const ls = between(0, 0.1);
    style.letterSpacing = { min: -ls, desired: r() < 0.7 ? 0 : between(-ls, ls), max: ls * between(0.5, 2) };
  }
  if (r() < 0.5) style.glyphScaling = { min: between(0.95, 1), desired: 1, max: between(1, 1.05) };
  if (font === noto && r() < 0.7) style.widthAxis = { enabled: true, min: between(62.5, 90), desired: 90, max: between(90, 100) };
  if (arabic && r() < 0.6) style.kashida = { enabled: true, max: between(0, 7) };
  if (r() < 0.3) style.singleWord = pick(["center", "end", "full"]);
  const width = between(60, 400);
  const frame = r() < 0.2
    ? createFrame(10, 10, width, 4000, { wraps: [{ points: ellipse(10 + width / 2, 60, width / 4, 40), offset: 4 }] })
    : createFrame(10, 10, width, 4000);
  return { paragraph: { text, style }, frame };
}

test("the fast path agrees with the solver on 200 random paragraphs", () => {
  const stats = {};
  for (let seed = 1; seed <= 200; seed++) {
    const { paragraph, frame } = paragraphFor(seed);
    try {
      compose({ paragraphs: [paragraph] }, frame, { shape, hyphenate, bidi, modifiers: registry, checkFast: true, stats });
    } catch (error) {
      error.message = `seed ${seed}: ${error.message}`;
      throw error;
    }
  }
  // Most lines went the fast way, and only chosen ones were built.
  assert.ok(stats.fast > 10 * stats.evaluated, `${stats.fast} fast, ${stats.evaluated} on the general path`);
  assert.ok(stats.built < stats.fast / 2);
});

test("the fast path and the general path choose the same lines", () => {
  for (let seed = 201; seed <= 240; seed++) {
    const { paragraph, frame } = paragraphFor(seed);
    const set = (fast) => compose({ paragraphs: [paragraph] }, frame, { shape, hyphenate, bidi, modifiers: registry, fast }).lines
      .map((line) => ({ start: line.start, end: line.end, baseline: line.baseline, cost: line.cost, xs: line.items.map((item) => item.x), meta: line.meta }));
    assert.deepEqual(set(true), set(false), `seed ${seed}`);
  }
});

test("which stacks the fast path takes: all but those with lineEnd or fitsLine", () => {
  const text = long(SAMPLES.english.text).slice(0, 1500);
  // Direction sets the English right to left: every line runs against the
  // paragraph, so all are built.
  for (const modifier of modifierList.filter(({ id }) => id !== "paragraph-direction")) {
    const stats = {};
    const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify"), M(modifier.id)] };
    compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, 250, 1e5), { shape, hyphenate, bidi, modifiers: registry, stats });
    const general = Boolean(modifier.lineEnd || modifier.fitsLine);
    assert.equal(stats.fast === 0, general, `${modifier.id}: ${stats.fast} fast, ${stats.evaluated} on the general path`);
    if (!general) assert.ok(stats.fast > 10 * stats.evaluated, `${modifier.id}: ${stats.fast} fast, ${stats.evaluated} on the general path`);
  }
});

test("a breakPenalty hook that reads the line number: nodes aren't merged, the lines are those of full nodes", () => {
  // Penalizes breaks on even lines, so line numbers matter, where kashida
  // and wide word spacing let paths of different lengths meet at a break.
  const even = { id: "even", breakPenalty: (candidate, ctx) => (ctx.lineIndex % 2 === 0 ? 300 : 0) };
  const style = {
    font: naskh, fontSize: 12, leading: 15, direction: "rtl", composer: "paragraph", modifiers: [M("justify"), M("even")],
    kashida: { enabled: true, max: 7 }, wordSpacing: { min: 0.8, desired: 1, max: 4 },
  };
  const set = (fast, stats) => compose({ paragraphs: [{ text: long(SAMPLES.arabic.text), style }] }, createFrame(0, 0, 200, 1e5),
    { shape, bidi, modifiers: { ...registry, even }, fast, stats }).lines.map((line) => [line.end, line.baseline, line.cost]);
  const stats = {};
  assert.deepEqual(set(true, stats), set(false));
  assert.ok(stats.fast > 0);
});

test("text wrap: rows differ, so nodes keep their rows, and the lines are the general path's", () => {
  const text = long(SAMPLES.english.text);
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify")] };
  const frame = createFrame(0, 0, 250, 1e5, { wraps: [{ points: ellipse(125, 200, 60, 120), offset: 6 }] });
  const set = (fast) => compose({ paragraphs: [{ text, style }] }, frame, { shape, hyphenate, bidi, modifiers: registry, fast })
    .lines.map((line) => [line.end, line.baseline, line.span.x0, line.cost]);
  assert.deepEqual(set(true), set(false));
});

test("modifiers that only align, by line number or the line: nodes merged, each line placed by its own number", () => {
  const text = long(SAMPLES.english.text);
  for (const modifiers of [
    [M("alternate-left-right-rag", { count: "story" })],
    [M("short-last-line-to-end"), M("semi-justify")],
    [M("alternate-left-right-rag"), M("semi-justify")],
  ]) {
    const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers, hyphenation: { enabled: true } };
    const set = (fast, stats) => compose({ paragraphs: [{ text, style }, { text: text.slice(0, 900), style }] }, createFrame(0, 0, 250, 1e5),
      { shape, hyphenate, bidi, modifiers: registry, fast, stats, checkFast: fast })
      .lines.map((line) => [line.end, line.baseline, line.cost, line.items.map((item) => item.x)]);
    const stats = {};
    assert.deepEqual(set(true, stats), set(false), JSON.stringify(modifiers));
    assert.ok(stats.fast > 10 * stats.evaluated, `${stats.fast} fast, ${stats.evaluated} on the general path`);
  }
});

function long(text) {
  const joined = text.split("\n").filter(Boolean).join(" ");
  return `${joined} ${joined} ${joined}`;
}

test("an axis between two word spaces equally near it: the same line as the general path's", () => {
  // Three words alike: their two spaces stand either side of the middle.
  // Nearly equal ones are left to the general path, whose sums decide.
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify"), M("center-on-word-space")] };
  const stats = {};
  const set = (fast) => compose({ paragraphs: [{ text: "mum mum mum", style }] }, createFrame(0, 0, 300, 100),
    { shape, bidi, modifiers: registry, fast, stats, checkFast: fast }).lines.map((line) => line.items.map((item) => item.x));
  assert.deepEqual(set(true), set(false));
});

test("a paragraph that ends in spaces, with glue that reads isLastLine: no line of only a space", () => {
  // The last line and the one before its trailing space hold the same
  // text and cost the same: rounding mustn't choose the shorter.
  const style = {
    font: garamond, fontSize: 12, leading: 15, composer: "single-line",
    modifiers: [M("semi-justify", { lastLine: true })], letterSpacing: { min: -0.05, desired: 0, max: 0.1 },
  };
  for (let n = 3; n < 20; n++) {
    const text = `${words.latin.slice(0, n).join(" ")}  `;
    for (const width of [120, 180, 240]) {
      const set = (fast) => compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, width, 1000), { shape, hyphenate, bidi, modifiers: registry, fast })
        .lines.map((line) => [line.start, line.end, line.cost, line.items.every((item) => item.isSpace)]);
      const lines = set(true);
      assert.deepEqual(lines, set(false), `${n} words, width ${width}`);
      assert.ok(!lines.some(([, , , spaces]) => spaces), `${n} words, width ${width}: ${JSON.stringify(lines)}`);
    }
  }
});

test("a lineSpan hook that reads the line number: nodes aren't merged, the lines are those of full nodes", () => {
  const odd = { id: "odd", lineSpan: (span, items, ctx) => (ctx.lineIndex % 2 ? { x0: span.x0 + 30, x1: span.x1 } : span) };
  const style = {
    font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify"), M("odd")], tolerance: 10000,
    wordSpacing: { min: 0.5, desired: 1, max: 4 }, hyphenation: { enabled: true },
  };
  const text = long(SAMPLES.english.text).slice(0, 3000);
  for (const width of [100, 120]) {
    const set = (fast) => compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, width, 1e5), { shape, hyphenate, bidi, modifiers: { ...registry, odd }, fast })
      .lines.map((line) => [line.end, line.span.x0, line.cost]);
    assert.deepEqual(set(true), set(false), `width ${width}`);
  }
});

test("glue that changes a space's limits in place: the paragraph's own aren't changed", () => {
  const wide = {
    id: "wide",
    glue(space, ctx) {
      if (space.kind === "space") space.limits.stretch *= 2;
      space.shrink = space.limits.shrink;
      space.stretch = space.limits.stretch;
      if (ctx.isLastLine) space.overstretch = false;
    },
    pins: (line) => [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }],
  };
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("wide")], wordSpacing: { min: 0.8, desired: 1, max: 1.5 } };
  for (let n = 3; n < 40; n += 3) {
    for (const width of [150, 250]) {
      compose({ paragraphs: [{ text: words.latin.slice(0, n).join(" "), style }] }, createFrame(0, 0, width, 1e5),
        { shape, bidi, modifiers: { ...registry, wide }, checkFast: true });
    }
  }
});

test("a pin by item index: the line is built, and held as on the general path", () => {
  const pinner = { id: "pinner", pins: (line) => [{ at: "item", item: 0, x: line.span.x0 + 20, required: true }] };
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify"), M("pinner")] };
  const set = (fast) => compose({ paragraphs: [{ text: long(SAMPLES.english.text).slice(0, 800), style }] }, createFrame(0, 0, 250, 1e5),
    { shape, bidi, modifiers: { ...registry, pinner }, fast }).lines.map((line) => [line.end, line.items.map((item) => item.x)]);
  assert.deepEqual(set(true), set(false));
});

test("an anchor on a character outside the Basic Multilingual Plane: matched whole", () => {
  const text = "one 😀 two three 🍀 four five six 😀 seven eight nine 🍀 ten eleven twelve 😀 thirteen";
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "single-line", modifiers: [M("mesostic", { string: "😀🍀" })] };
  const set = (fast) => compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, 120, 1000), { shape, bidi, modifiers: registry, fast })
    .lines.map((line) => line.pins.length);
  // 😀 held; no 🍀 on the second line, so it's carried over; 🍀 held, then 😀.
  assert.deepEqual(set(true), [1, 0, 1, 1]);
  assert.deepEqual(set(false), [1, 0, 1, 1]);
});

test("alternate justified rag with an axis: ragged lines not stretched, on the axis", () => {
  const text = long(SAMPLES.english.text).slice(0, 1500);
  for (const composer of ["paragraph", "single-line"]) {
    const style = { font: garamond, fontSize: 12, leading: 15, composer, hyphenation: { enabled: true }, modifiers: [M("alternate-justified-rag"), M("center-on-word-space")] };
    const { lines } = compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, 250, 1e5), { shape, hyphenate, bidi, modifiers: registry });
    lines.forEach((line, k) => {
      assert.ok(!line.meta.overflow, `${composer} line ${k} overflows`);
      if (k % 2 === 0) return;
      // Natural, or shrunk where only that keeps the axis in the span.
      assert.ok((line.meta.wordSpace ?? 1) <= 1, `${composer} line ${k}: ${line.meta.wordSpace}`);
      assert.deepEqual(line.pins.map((pin) => pin.at), ["expansion"], `${composer} line ${k}`);
    });
  }
});
