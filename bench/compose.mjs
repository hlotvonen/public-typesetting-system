// Composing long paragraphs, timed (plan-performance.md, 5.0): each case
// composed warm, best of N runs, with the composers' counts of their work:
// fresh, and with options.cache kept between runs, as the demo keeps it
// between redraws.
// Not part of npm test: timings are too noisy to assert.
//
// Run with: npm run bench [-- N] [-- filter]
//   N, a number: runs per case (default 5)
//   filter: only cases whose name includes it

import fs from "node:fs";
import * as hb from "harfbuzzjs";
import bidiFactory from "bidi-js";
import { compose, createFrame } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { createHyphenator } from "../src/hyphenator.js";
import { bidiOf } from "../src/bidi.js";
import modifierList from "../modifiers/index.js";
import { SAMPLES } from "../demo/samples.js";

const { loadFont, shape } = shaperOf(hb);
const bidi = bidiOf(bidiFactory());

const args = process.argv.slice(2);
const runs = Number(args.find((a) => /^\d+$/.test(a)) ?? 5);
const filter = args.find((a) => !/^\d+$/.test(a)) ?? "";

const root = new URL("../", import.meta.url);
const read = (path) => fs.readFileSync(new URL(path, root));
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const garamond = loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond");
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const hyphenate = createHyphenator(read("hyphenation/hyph-en-us.pat.txt").toString(), read("hyphenation/hyph-en-us.hyp.txt").toString());

// The samples' paragraphs joined into one, repeated to about `length`
// characters: the Arabic about as long as the news article that once crashed
// the demo (plan-performance.md, 1).
const long = (text, length) => {
  const joined = text.split("\n").filter(Boolean).join(" ");
  return Array.from({ length: Math.ceil(length / (joined.length + 1)) }, () => joined).join(" ");
};
const ARABIC = long(SAMPLES.arabic.text, 4400);
const ENGLISH = long(SAMPLES.english.text, 4400);

const M = (id, params = {}) => ({ id, enabled: true, params });
// The settings of section 2's measurements: Noto Naskh Arabic, 12/15 pt, 305
// pt wide, letter spacing −2 to 2%, glyph scaling 98 to 101%.
const arabic = {
  text: ARABIC, width: 305,
  style: {
    font: naskh, fontSize: 12, leading: 15, direction: "rtl", language: "ar",
    letterSpacing: { min: -0.02, desired: 0, max: 0.02 }, glyphScaling: { min: 0.98, desired: 1, max: 1.01 },
  },
};
const english = {
  text: ENGLISH, width: 305,
  style: { font: garamond, fontSize: 12, leading: 15, language: "en", hyphenation: { enabled: true } },
};
const kashida = (max) => (max > 0 ? { kashida: { enabled: true, max } } : {});

const cases = [];
for (const composer of ["paragraph", "single-line"]) {
  for (const max of composer === "paragraph" ? [0, 1, 7] : [7]) {
    cases.push([`arabic, ${composer}, justify, kashida ${max}`, arabic, { composer, modifiers: [M("justify")], ...kashida(max) }]);
  }
}
cases.push(["arabic, paragraph, justify, kashida 7, no letter or glyph ranges", arabic, {
  composer: "paragraph", modifiers: [M("justify")], ...kashida(7), letterSpacing: {}, glyphScaling: {},
}]);
cases.push(["arabic, paragraph, justify + alternate-left-right-rag, kashida 7", arabic, {
  composer: "paragraph", modifiers: [M("justify"), M("alternate-left-right-rag")], ...kashida(7),
}]);
for (const composer of ["paragraph", "single-line"]) {
  cases.push([`english, ${composer}, justify`, english, { composer, modifiers: [M("justify")] }]);
}
cases.push(["english, paragraph, justify + alternate-left-right-rag", english, { composer: "paragraph", modifiers: [M("justify"), M("alternate-left-right-rag")] }]);
cases.push(["english, paragraph, semi-justify + short last line to end", english, { composer: "paragraph", modifiers: [M("short-last-line-to-end"), M("semi-justify")] }]);
cases.push(["english, paragraph, justify + center on a word space", english, { composer: "paragraph", modifiers: [M("justify"), M("center-on-word-space")] }]);
for (const id of ["tex-justify", "soft-justify", "stretch-sentence-spaces", "alternate-justified-rag", "rag-shaper", "rag-pattern", "mesostic", "rag-no-word-on-air"]) {
  cases.push([`english, paragraph, ${id}`, english, { composer: "paragraph", modifiers: [M(id)] }]);
}

// Best of `runs`, after one run to warm up, in ms.
function time(run) {
  run();
  let best = Infinity;
  for (let n = 0; n < runs; n++) {
    const t = performance.now();
    run();
    best = Math.min(best, performance.now() - t);
  }
  return best;
}

const rows = [];
const parts = [
  ["bidi levels, arabic", () => bidi.levels(ARABIC, "rtl")],
  ["shaping the arabic in one call", () => shape({ text: ARABIC, style: { font: naskh, fontSize: 12 }, direction: "rtl", script: "Arab", language: "ar" })],
  ["hyphenating the english", () => hyphenate(ENGLISH)],
];
for (const [name, run] of parts) {
  if (name.includes(filter)) rows.push([name, time(run), null, null, ""]);
}
for (const [name, { text, width, style }, more] of cases) {
  if (!name.includes(filter)) continue;
  const story = { paragraphs: [{ text, style: { ...style, ...more } }] };
  const run = (stats, cache, nudge = 0) => compose(story, createFrame(0, 0, width + nudge, 100000),
    { shape, hyphenate, bidi, modifiers: registry, stats, cache });
  const stats = {};
  const { lines } = run(stats);
  const ms = time(() => run());
  // Cached: the shaping and breaks kept, the paragraph set again, in a frame
  // a thousandth of a point wider or narrower each time. Reused: set before,
  // in the same frame.
  const cache = {};
  let nudge = 0;
  const cached = time(() => run(undefined, cache, (nudge = 0.001 - nudge)));
  const reused = time(() => run(undefined, cache));
  rows.push([name, ms, cached, reused, `${lines.length} lines, ${stats.fast} fast, ${stats.evaluated} general, ${stats.built} built, ${stats.copied} copied, ${stats.nodes} nodes`]);
}

console.log(`Arabic ${ARABIC.length} characters, English ${ENGLISH.length}; best of ${runs}, warm.\n`);
const wide = Math.max(...rows.map(([name]) => name.length));
console.log(`${"".padEnd(wide)}  ${"fresh".padStart(11)}  ${"cached".padStart(11)}  ${"reused".padStart(11)}`);
for (const [name, ms, cached, reused, counts] of rows) {
  const cell = (value) => (value === null ? "" : `${value.toFixed(value < 1 ? 2 : 1)} ms`).padStart(11);
  console.log(`${name.padEnd(wide)}  ${cell(ms)}  ${cell(cached)}  ${cell(reused)}  ${counts}`);
}
