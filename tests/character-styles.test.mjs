// Character styles: a run's tracking, horizontal scale, language, all caps,
// superscript and subscript, and baseline shift in the engine; paint,
// underline and strikethrough, skew and vertical scale in the renderers.
// With a stand-in shaper (letters 10 wide at size 10, spaces 5, one item per
// character, "fi" a ligature), and with harfbuzzjs and EB Garamond.

import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import * as hb from "harfbuzzjs";
import { compose, createFrame, POSITIONS, runsOf } from "../src/engine.js";
import { underlinesOf, underlineMarks, linePaints, render, tinted, FAUX_BOLD } from "../src/render.js";
import { shaperOf } from "../src/shaper.js";
import modifierList from "../modifiers/index.js";

const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));

const font = { ascender: 0.8, descender: -0.2, upem: 1000, glyphPath: () => "M0 0L1 1Z" };
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);

// The stand-in shaper. Each segment it's given is kept in asked. With
// "sups" or "subs" among its features, a digit gets another glyph, as a
// font with superior figures gives it.
function standIn(asked = []) {
  return (segment) => {
    asked.push(segment);
    const { text, style: { fontSize } } = segment;
    const scale = fontSize / 10;
    const own = (segment.features ?? []).some((tag) => tag === "sups" || tag === "subs");
    const items = [];
    for (let k = 0; k < text.length; k++) {
      const char = text[k];
      if (char === "i" && text[k - 1] === "f") {
        items[items.length - 1].width += 10 * scale; // the fi ligature: one item, char of the f
        continue;
      }
      items.push({
        kind: "glyph", gid: own && /\d/.test(char) ? 100 + char.charCodeAt(0) : char.charCodeAt(0), char: k, font, size: fontSize,
        width: (char === " " ? 5 : 10) * scale, ascent: 8 * scale, descent: 2 * scale, isSpace: char === " ", x: 0,
      });
    }
    return items;
  };
}

function set(text, runs, { width = 1000, shape = standIn(), hyphenate, style = {} } = {}) {
  const paragraph = { text, runs, style: { font, fontSize: 10, leading: 12, ...style } };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, width, 1000), { shape, hyphenate }).lines;
}
const itemsOf = (lines) => lines.flatMap((line) => line.items);

test("runs that differ in a character attribute aren't merged", () => {
  const style = { font, fontSize: 10, leading: 12 };
  for (const attributes of [{ tracking: 50 }, { horizontalScale: 0.9 }, { language: "fi" }, { allCaps: true },
    { position: "superscript" }, { baselineShift: 2 }]) {
    const runs = runsOf({ text: "aaaa", runs: [{ start: 2, end: 4, ...attributes }] }, style);
    assert.equal(runs.length, 2, JSON.stringify(attributes));
  }
  // The same attributes, given twice, are one run; the style gives them too.
  assert.equal(runsOf({ text: "aaaa", runs: [{ start: 0, end: 2, tracking: 50 }, { start: 2, end: 4, tracking: 50 }] }, style).length, 1);
  assert.equal(runsOf({ text: "aaaa", runs: [{ start: 2, end: 4, tracking: 50 }] }, { ...style, tracking: 50 }).length, 1);
});

test("with fallback fonts, runs keep their attributes, not merged into their neighbours", () => {
  const fallback = { ...font, covers: () => true };
  const items = itemsOf(set("abcd", [{ start: 0, end: 2, tracking: 100, features: ["smcp"] }], { style: { fallbackFonts: [fallback] } }));
  assert.deepEqual(items.map((item) => item.width), [11, 11, 10, 10]);
});

test("tracking: thousandths of an em after each character, once a cluster", () => {
  const items = itemsOf(set("abc fit", [{ start: 0, end: 7, tracking: 100 }]));
  // 100/1000 of 10 pt: a point after each character, the space's too.
  assert.deepEqual(items.map((item) => item.width), [11, 11, 11, 6, 21, 11]);
  const plain = itemsOf(set("abc", []));
  assert.deepEqual(plain.map((item) => item.width), [10, 10, 10]);
});

test("horizontal scale: each glyph's advance and drawing, glyph scaling on top", () => {
  const items = itemsOf(set("ab", [{ start: 0, end: 2, horizontalScale: 0.5 }]));
  assert.deepEqual(items.map((item) => [item.width, item.scaleX]), [[5, 0.5], [5, 0.5]]);
  // Justified by glyph scaling, its scale multiplies the run's.
  const style = { glyphScaling: { min: 1, desired: 1, max: 2 }, singleWord: "full", modifiers: [{ id: "justify", enabled: true, params: {} }] };
  // Its first line justified, its last not.
  const paragraph = { text: "ab cd", runs: [{ start: 0, end: 5, horizontalScale: 0.5 }], style: { font, fontSize: 10, leading: 12, ...style } };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 15, 100), { shape: standIn(), modifiers: registry }).lines;
  near(line.items[0].scaleX, 0.5 * 1.5, "scaled");
  near(line.meta.glyphScale, 1.5, "the meta is justification's");
});

test("language: each run's goes to the shaper, and hyphenation is asked in each", () => {
  const asked = [];
  const calls = [];
  const hyphenate = (text, language) => {
    calls.push(language);
    return [...text.matchAll(/\p{L}{4}/gu)].map((m) => m.index + 2); // the middle of every four letters
  };
  const text = "abcd efgh";
  const lines = set(text, [{ start: 5, end: 9, language: "fi" }],
    { shape: standIn(asked), hyphenate, style: { language: "en", hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } }, width: 30 });
  // The text, and the pieces before a hyphen, each in its run's language.
  for (const segment of asked.filter((s) => /\p{L}/u.test(s.text))) {
    assert.equal(segment.language, /[e-h]/.test(segment.text) ? "fi" : "en", segment.text);
  }
  assert.ok(asked.some((segment) => segment.text === "efgh"));
  assert.deepEqual(calls.sort(), ["en", "fi"]);
  // Each language's points only in its own text: abcd breaks in English, efgh in Finnish.
  assert.ok(lines.length >= 2);
  const one = [];
  set(text, [], { hyphenate: (t, language) => { one.push(language); return []; }, style: { hyphenation: { enabled: true } } });
  assert.deepEqual(one, [undefined], "one call with no language");
});

test("all caps: the text uppercased in its language, each item's char the text's as it is", () => {
  const asked = [];
  const items = itemsOf(set("aß ifa", [{ start: 0, end: 6, allCaps: true, language: "tr" }], { shape: standIn(asked) }));
  assert.ok(asked.some((segment) => segment.text === "ASS İFA"), asked.map((s) => s.text).join("|"));
  // ß is SS, both its char; Turkish i is İ.
  assert.deepEqual(items.map((item) => item.char), [0, 1, 1, 2, 3, 4, 5]);
  // Only the run is cased: its context outside it isn't.
  const partly = [];
  set("abc", [{ start: 1, end: 2, allCaps: true }], { shape: standIn(partly) });
  assert.ok(partly.some((segment) => segment.text === "B" && segment.context.text === "aBc"));
});

test("all caps: a hyphen breaks the cased word where the text's does", () => {
  const hyphenate = (text) => (text.startsWith("straße") ? [4] : []);
  const lines = set("straße", [{ start: 0, end: 6, allCaps: true }],
    { hyphenate, width: 50, style: { hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } } });
  assert.deepEqual(lines.map((line) => line.items.map((item) => item.char)), [[0, 1, 2, 3, -1], [4, 4, 5]]);
});

test("superscript and subscript: smaller and moved, unless the font has its own glyphs", () => {
  // The stand-in has superior and inferior figures, but no letters.
  const { size, position } = POSITIONS.superscript;
  const [plain, up] = itemsOf(set("xa", [{ start: 1, end: 2, position: "superscript" }]));
  near(up.size, 10 * size);
  near(up.width, 10 * size);
  near(up.dy, 10 * position);
  near(up.rise, 10 * position);
  assert.equal(plain.dy, undefined);
  const [, down] = itemsOf(set("xa", [{ start: 1, end: 2, position: "subscript" }]));
  near(down.dy, 10 * POSITIONS.subscript.position);
  assert.ok(down.dy < 0);
  // The font's superior figure: its own glyph, at the text's size, not moved.
  const withFigures = itemsOf(set("x2", [{ start: 1, end: 2, position: "superscript" }]))[1];
  assert.equal(withFigures.gid, 100 + "2".charCodeAt(0));
  assert.equal(withFigures.size, 10);
  assert.equal(withFigures.dy, undefined);
  // A letter it has none for: the whole run set smaller.
  const letters = itemsOf(set("xa2", [{ start: 1, end: 3, position: "superscript" }]));
  near(letters[1].size, 10 * size);
  near(letters[2].size, 10 * size);
  // A font that says it has no sups isn't asked for them.
  const asked = [];
  const without = { ...font, hasFeature: () => false };
  const paragraph = { text: "2", runs: [{ start: 0, end: 1, position: "superscript" }], style: { font: without, fontSize: 10, leading: 12 } };
  compose({ paragraphs: [paragraph] }, createFrame(0, 0, 100, 100), { shape: standIn(asked) });
  assert.ok(asked.every((segment) => !segment.features.includes("sups")));
});

test("baseline shift: in each glyph's dy, the line's height as it was", () => {
  const [shifted] = set("ab", [{ start: 1, end: 2, baselineShift: 3 }]);
  const [plain] = set("ab", []);
  assert.equal(shifted.items[0].dy, undefined);
  assert.equal(shifted.items[1].dy, 3);
  assert.equal(shifted.items[1].rise, 3);
  assert.deepEqual([shifted.ascent, shifted.descent, shifted.leading, shifted.baseline], [plain.ascent, plain.descent, plain.leading, plain.baseline]);
  // The hyphen of a shifted word is shifted too.
  const lines = set("abcdef", [{ start: 0, end: 6, baselineShift: -2 }], {
    hyphenate: () => [3], width: 40, style: { hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } },
  });
  assert.equal(lines[0].items.at(-1).char, -1);
  assert.equal(lines[0].items.at(-1).dy, -2);
});

test("paint: each character's fill and stroke, and items of no char take the text's before them", () => {
  const lines = set("ab cd", [], { width: 1000 });
  const paintOf = (paragraph, char) => (char < 2 ? { fill: "#ff0000" } : char === 3 ? { stroke: "blue", strokeWeight: 2 } : null);
  const svg = render({ lines, items: [] }, null, createFrame(0, 0, 100, 100), "", { paintOf });
  assert.equal((svg.match(/fill="#ff0000"/g) ?? []).length, 2);
  assert.equal((svg.match(/stroke="blue" stroke-width="200"/g) ?? []).length, 1, "2 pt in font units at 10 pt");
  const hyphenated = { paragraph: 0, items: [{ char: 0 }, { char: 1 }, { char: -1 }], tail: 0 };
  assert.deepEqual(linePaints(hyphenated, (p, char) => ({ fill: String(char) })).map((paint) => paint.fill), ["0", "1", "1"]);
  const marker = { paragraph: 0, items: [{ char: -1 }, { char: 0 }], tail: 0 };
  assert.deepEqual(linePaints(marker, (p, char) => ({ fill: String(char) })).map((paint) => paint.fill), ["0", "0"]);
  assert.equal(linePaints(marker, undefined), null);
});

test("tint: a hex or rgb() color mixed with white, another drawn at its opacity", () => {
  assert.deepEqual(tinted("#ff0000", 0.5), { color: "rgb(255,128,128)", opacity: 1 });
  assert.deepEqual(tinted("rgb(0, 0, 0)", 0.25), { color: "rgb(191,191,191)", opacity: 1 });
  assert.deepEqual(tinted("navy", 0.4), { color: "navy", opacity: 0.4 });
  assert.deepEqual(tinted("#000"), { color: "#000", opacity: 1 });
});

test("underline and strikethrough: a segment over consecutive items drawn alike, trailing spaces left out", () => {
  const [line] = set("ab cd ", [{ start: 3, end: 5, fontSize: 20 }]);
  const underlined = linePaints(line, () => ({ underline: true }));
  const segments = underlinesOf(line, underlined);
  // "ab " at 10 pt, "cd" at 20 pt: two segments, the trailing space left out.
  assert.equal(segments.length, 2);
  near(segments[0].x0, 0);
  near(segments[0].x1, 25);
  near(segments[1].x1, 25 + 40);
  // The default metrics: the line's top 0.075 em below the baseline, 0.05 em thick.
  near(segments[0].y, line.baseline + (0.075 + 0.025) * 10);
  near(segments[0].thickness, 0.5);
  // Given settings: offset to the middle, weight, color; strikethrough above.
  const [given] = underlinesOf(line, linePaints(line, (p, char) => (char < 2 ? { underline: { offset: 2, weight: 1, color: "red" } } : null)));
  assert.deepEqual([given.x0, given.x1, given.y, given.thickness, given.color], [0, 20, line.baseline + 2, 1, "red"]);
  const [struck] = underlinesOf(line, linePaints(line, (p, char) => (char < 2 ? { strikethrough: { offset: 3 }, fill: "green" } : null)));
  assert.deepEqual([struck.y, struck.color], [line.baseline - 3, "green"]);
  // A raised run's underline is raised with it.
  const [up] = set("ab", [{ start: 0, end: 2, baselineShift: 4 }]);
  const [raised] = underlinesOf(up, linePaints(up, () => ({ underline: { offset: 1 } })));
  near(raised.y, up.baseline - 4 + 1);
});

test("underline styles: dashed, dotted, double and wavy, with a gap color", () => {
  const segment = { x0: 0, x1: 20, y: 50, thickness: 1, color: "#000", opacity: 1 };
  assert.deepEqual(underlineMarks(segment).map(({ kind, x, y, width, height }) => [kind, x, y, width, height]), [["rect", 0, 49.5, 20, 1]]);
  const dashed = underlineMarks({ ...segment, style: "dashed", gap: "#f00" });
  // The gap's color behind, then dashes 3 long, 1.5 apart.
  assert.equal(dashed[0].fill, "#f00");
  assert.deepEqual(dashed.slice(1).map((mark) => mark.x), [0, 4.5, 9, 13.5, 18]);
  near(dashed[dashed.length - 1].width, 2, "the last cut at the end");
  const double = underlineMarks({ ...segment, style: "double" });
  assert.deepEqual(double.map((mark) => mark.y), [48.5, 50.5]);
  const [dots] = underlineMarks({ ...segment, style: "dotted" });
  assert.equal((dots.d.match(/M/g) ?? []).length, 10);
  const [wave] = underlineMarks({ ...segment, style: "wavy" });
  assert.equal(wave.stroke, "#000");
  assert.ok(wave.d.startsWith("M0 50Q1 49 2 50Q3 51 4 50"), wave.d);
  // From the paint: its style and gap.
  const [line] = set("ab", []);
  const [styled] = underlinesOf(line, linePaints(line, () => ({ underline: { style: "wavy", gap: "#0f0" } })));
  assert.deepEqual([styled.style, styled.gap], ["wavy", "#0f0"]);
});

test("faux bold: each glyph stroked in its fill, unless it has a stroke", () => {
  const lines = set("a", []);
  const svg = render({ lines, items: [] }, null, createFrame(0, 0, 100, 100), "", { paintOf: () => ({ fauxBold: true, fill: "#123456" }) });
  // In font units: FAUX_BOLD of the size (10), at 0.01 a unit.
  assert.match(svg, new RegExp(`stroke="#123456" stroke-width="${FAUX_BOLD * 10 / 0.01}"`));
  const stroked = render({ lines, items: [] }, null, createFrame(0, 0, 100, 100), "", { paintOf: () => ({ fauxBold: true, stroke: "#ff0000" }) });
  assert.ok(stroked.includes('stroke="#ff0000"') && !stroked.includes('stroke="#000"'));
});

test("skew and vertical scale: each glyph's transform", () => {
  const lines = set("a", []);
  const svg = render({ lines, items: [] }, null, createFrame(0, 0, 100, 100), "", { paintOf: () => ({ skew: 12, verticalScale: 2 }) });
  assert.match(svg, /skewX\(-12\) scale\(0\.01 -0\.02\)/);
});

// With harfbuzzjs and EB Garamond.
const { loadFont, shape } = shaperOf(hb);
const garamond = loadFont(fs.readFileSync(new URL("../fonts/EBGaramond.ttf", import.meta.url)), "EB Garamond");

test("EB Garamond: its underline and strikeout, and its superior figures", () => {
  assert.ok(garamond.underline.thickness > 0 && garamond.underline.position < 0);
  assert.ok(garamond.strikeout.thickness > 0 && garamond.strikeout.position > 0);
  assert.equal(garamond.hasFeature("sups"), true);
  const paragraph = (runs) => ({ text: "x2", runs, style: { font: garamond, fontSize: 12, leading: 14 } });
  const [plain] = compose({ paragraphs: [paragraph([])] }, createFrame(0, 0, 200, 100), { shape }).lines;
  const [up] = compose({ paragraphs: [paragraph([{ start: 1, end: 2, position: "superscript" }])] }, createFrame(0, 0, 200, 100), { shape }).lines;
  assert.notEqual(up.items[1].gid, plain.items[1].gid, "the font's own superior 2");
  assert.equal(up.items[1].size, 12);
  assert.equal(up.items[1].rise, undefined);
});

test("EB Garamond: all caps ß is SS, its chars the text's", () => {
  const paragraph = { text: "Straße", runs: [{ start: 0, end: 6, allCaps: true, language: "de" }], style: { font: garamond, fontSize: 12, leading: 14 } };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 400, 100), { shape }).lines;
  assert.deepEqual(line.items.map((item) => item.char), [0, 1, 2, 3, 4, 4, 5]);
});

test("EB Garamond: an underline skipping descenders, broken under g and p", () => {
  const paragraph = { text: "agape", runs: [], style: { font: garamond, fontSize: 24, leading: 28 } };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 400, 100), { shape }).lines;
  const whole = underlinesOf(line, linePaints(line, () => ({ underline: true })));
  const skipping = underlinesOf(line, linePaints(line, () => ({ underline: { skipInk: true } })));
  assert.equal(whole.length, 1);
  assert.ok(skipping.length >= 3, `${skipping.length} pieces`);
  // Each piece inside the whole, clear of the ink the line crosses (in a
  // descender's bowl, between its strokes, it's drawn).
  const scale = 24 / garamond.upem;
  for (const item of line.items) {
    const baseline = line.baseline;
    const bottom = (baseline - whole[0].y - whole[0].thickness / 2) / scale;
    const top = (baseline - whole[0].y + whole[0].thickness / 2) / scale;
    for (const [left, right] of garamond.inkAcross(item.gid, bottom, top, item.variations)) {
      const [a, b] = [item.x + left * scale, item.x + right * scale];
      for (const piece of skipping) assert.ok(piece.x1 <= a || piece.x0 >= b, `${piece.x0}–${piece.x1} over ink at ${a}–${b}`);
    }
  }
  for (const piece of skipping) assert.ok(piece.x0 >= whole[0].x0 - 1e-6 && piece.x1 <= whole[0].x1 + 1e-6);
});

test("EB Garamond: small caps, the font's own; capitals at 70% where it has none", () => {
  const paragraph = (runs) => ({ text: "Ab", runs, style: { font: garamond, fontSize: 12, leading: 14 } });
  const [plain] = compose({ paragraphs: [paragraph([])] }, createFrame(0, 0, 200, 100), { shape }).lines;
  const [small] = compose({ paragraphs: [paragraph([{ start: 0, end: 2, smallCaps: "small" }])] }, createFrame(0, 0, 200, 100), { shape }).lines;
  assert.equal(garamond.hasFeature("smcp"), true);
  assert.equal(small.items[0].gid, plain.items[0].gid, "the capital as it is");
  assert.notEqual(small.items[1].gid, plain.items[1].gid, "the font's small capital b");
  assert.equal(small.items[1].size, 12);
});
