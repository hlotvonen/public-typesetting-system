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
import { compose, createFrame, ellipse } from "../engine.js";
import { loadFont, shape } from "../shaper.js";
import { createHyphenator } from "../hyphenator.js";
import { bidi } from "../bidi.js";
import modifierList from "../modifiers/index.js";
import { SAMPLES } from "../samples.js";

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
  latin: SAMPLES.english.text.split(/\s+/).filter(Boolean),
  arabic: SAMPLES.arabic.text.split(/\s+/).filter(Boolean),
};

const stacks = [
  [],
  [M("justify")],
  [M("justify", { lastLine: true })],
  [M("justify", { kashida: 2 })],
  [M("center")],
  [M("justify"), M("center")],
  [M("justify"), M("short-words")],
  [M("semi-justify")],
  [M("semi-justify", { lastLine: true }), M("center")],
  [M("alternate-rag")],
  [M("short-last-right"), M("justify")],
  [M("short-last-right", { shorter: 80 }), M("center")],
  [M("justify"), M("space-axis")],
  [M("space-axis", { position: 30 })],
  [M("justify", { lastLine: true }), M("space-axis", { position: 70 }), M("short-words")],
  [M("semi-justify"), M("space-axis")],
  [M("justify"), M("letter-axis")],
  [M("letter-axis", { letter: "E", matchCase: true, position: 40 })],
  [M("justify", { kashida: 2 }), M("letter-axis", { letter: "\u0644" })], // lam, which kashida may stretch before
  [M("tex-justify")],
  [M("tex-justify", { frenchSpacing: true }), M("center")],
  [M("sentence-justify")],
  [M("sentence-justify", { fallback: "justify" })],
  [M("soft-justify")],
  [M("soft-justify", { lastLine: true, zone: 12 }), M("center")],
  [M("soft-justify"), M("space-axis")],
  [M("alternate-justify")],
  [M("fuzzyD")],
  [M("soft-justify"), M("fuzzyD", { form: "round", shape: 100, lastLine: true })],
  [M("swiss-rag")],
  [M("soft-justify", { zone: 3 }), M("swiss-rag", { pattern: "0 18 6", strength: 100 })],
  [M("alternate-rag"), M("swiss-rag")],
  [M("continue-x"), M("justify")],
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
  for (const modifier of modifierList.filter(({ id }) => id !== "direction")) {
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
    [M("alternate-rag", { count: "story" })],
    [M("short-last-right"), M("semi-justify")],
    [M("alternate-rag"), M("semi-justify")],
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
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify"), M("space-axis")] };
  const stats = {};
  const set = (fast) => compose({ paragraphs: [{ text: "mum mum mum", style }] }, createFrame(0, 0, 300, 100),
    { shape, bidi, modifiers: registry, fast, stats, checkFast: fast }).lines.map((line) => line.items.map((item) => item.x));
  assert.deepEqual(set(true), set(false));
});
