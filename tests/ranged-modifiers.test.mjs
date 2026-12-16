// Modifiers a character style applies to some of a paragraph's text: runs
// carrying them (run.modifiers), params.ranges, the decorate hook and its
// shapes in the renderers, and the ranged modifiers (modifiers/character.js).
// With a stand-in shaper: letters 10 wide at size 10, spaces 5, one item per
// character.

import { test } from "node:test";
import assert from "node:assert/strict";
import { compose, createFrame } from "../src/engine.js";
import { linePaints, render } from "../src/render.js";
import modifierList from "../modifiers/index.js";
import characterList from "../modifiers/character.js";
import { inRanges, stretchesIn } from "../modifiers/util.js";
import { waveAt } from "../modifiers/wave.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000, glyphPath: () => "M0 0L1 1Z" };
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);

function shape(segment, variations) {
  const { text, style: { fontSize } } = segment;
  const scale = fontSize / 10;
  return [...text].map((char, k) => ({
    kind: "glyph", gid: char.charCodeAt(0), char: k, font: segment.style.font ?? font, size: fontSize, variations: variations ?? null,
    width: (char === " " ? 5 : 10) * scale, ascent: 8 * scale, descent: 2 * scale, isSpace: char === " ", x: 0,
  }));
}

const registry = Object.fromEntries([...modifierList, ...characterList].map((m) => [m.id, m]));

function set(text, runs, { width = 1000, modifiers = registry, hyphenate, style = {}, cache } = {}) {
  const paragraph = { text, runs, style: { font, fontSize: 10, leading: 12, ...style } };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, width, 1000), { shape, hyphenate, modifiers, cache });
}
const lineTexts = (lines, text) => lines.map((line) => line.items.filter((item) => item.char >= 0 && !item.isSpace)
  .map((item) => text[item.char]).join(""));
const use = (id, params = {}) => ({ id, params });

test("a run's modifiers join the stack after the style's, one for each set of params, with their ranges", () => {
  const calls = [];
  const spy = {
    id: "spy", params: { a: { type: "number", default: 1 } },
    styleRuns(runs, ctx, params) { calls.push(params); return runs; },
  };
  const order = [];
  const first = { id: "first", styleRuns(runs) { order.push("first"); return runs; } };
  const modifiers = { spy: { ...spy, styleRuns(runs, ctx, params) { order.push("spy"); return spy.styleRuns(runs, ctx, params); } }, first };
  const paragraph = {
    text: "aabbccddee",
    runs: [
      { start: 0, end: 2, modifiers: [use("spy")] },
      { start: 2, end: 4, modifiers: [use("spy", { a: 1 })] },
      { start: 6, end: 8, modifiers: [use("spy", { a: 2 })] },
      { start: 8, end: 10, modifiers: [{ id: "spy", params: {}, enabled: false }] },
    ],
    style: { font, fontSize: 10, leading: 12, modifiers: [{ id: "first", enabled: true, params: {} }] },
  };
  compose({ paragraphs: [paragraph] }, createFrame(0, 0, 1000, 1000), { shape, modifiers });
  assert.deepEqual(order, ["first", "spy", "spy"]);
  assert.deepEqual(calls, [{ a: 1, ranges: [{ start: 0, end: 4 }] }, { a: 2, ranges: [{ start: 6, end: 8 }] }]);
  assert.throws(() => set("ab", [{ start: 0, end: 1, modifiers: [use("nope")] }]), /Unknown modifier "nope"/);
});

test("inRanges: everywhere without ranges", () => {
  assert.equal(inRanges(undefined, 5), true);
  assert.equal(inRanges([{ start: 2, end: 4 }], 3), true);
  assert.equal(inRanges([{ start: 2, end: 4 }], 4), false);
});

test("decorate: shapes kept with the line, y up from its baseline, drawn under or over the text", () => {
  const box = {
    id: "box",
    decorate(line, ctx, params) {
      return [
        { kind: "rect", x: 0, y: -2, width: 20, height: 10, fill: "#ff0", layer: "under" },
        { kind: "path", d: "M0 0L10 10", stroke: "red", fill: "none", strokeWidth: 0.5 },
        { kind: "glyph", font, gid: 42, size: 10, x: 3, y: 12 },
        null,
      ].filter((s) => s === null || params.ranges[0].start === 0);
    },
  };
  const result = set("ab", [{ start: 0, end: 2, modifiers: [use("box")] }], { modifiers: { box } });
  const [line] = result.lines;
  assert.equal(line.decorations.length, 3);
  const svg = render(result, null, createFrame(0, 0, 100, 100));
  const baseline = line.baseline;
  const rect = svg.indexOf(`<rect x="0" y="${baseline - 8}" width="20" height="10" fill="#ff0"/>`);
  const glyph = svg.indexOf("<use href=\"#f");
  assert.ok(rect >= 0 && rect < glyph, "the rect is drawn first, under the text");
  assert.ok(svg.includes(`<path d="M0 0L10 10" transform="matrix(1 0 0 -1 0 ${baseline})" fill="none" stroke="red" stroke-width="0.5"/>`));
  assert.ok(svg.includes(`transform="translate(3 ${baseline - 12}) scale(0.01 -0.01)"`));
});

test("decorations are kept with a paragraph taken from the cache, as copies", () => {
  const box = { id: "box", decorate: () => [{ kind: "rect", x: 0, y: 0, width: 1, height: 1 }] };
  const cache = {};
  const options = { modifiers: { box }, cache };
  const runs = [{ start: 0, end: 2, modifiers: [use("box")] }];
  const before = set("ab", runs, options).lines[0];
  const after = set("ab", runs, options).lines[0];
  assert.deepEqual(after.decorations, before.decorations);
  assert.notEqual(after.decorations[0], before.decorations[0]);
});

test("stretchesIn: the items in ranges next to each other on a line, without its trailing spaces", () => {
  const text = "aa bb cc";
  const [line] = set(text, []).lines;
  const stretches = stretchesIn(line, [{ start: 0, end: 4 }, { start: 6, end: 8 }]);
  assert.deepEqual(stretches.map(({ x0, x1, start, end }) => ({ x0, x1, start, end })), [
    { x0: 0, x1: 35, start: 0, end: 4 }, { x0: 50, x1: 70, start: 6, end: 8 },
  ]);
  // A range ending at a space at the line's end leaves it out.
  const [first] = set("aa bb cc", [], { width: 50 }).lines;
  assert.deepEqual(stretchesIn(first, [{ start: 3, end: 8 }]).map(({ x0, x1 }) => [x0, x1]), [[25, 45]]);
});

test("Highlight: a shape on each line under the text, its ends open where the text goes on", () => {
  const text = "aa bb cc dd";
  const params = { shape: "both", padding: 1, color: "#ff0", outline: "#000", weight: 0.5 };
  const lines = set(text, [{ start: 3, end: 8, modifiers: [use("highlight", params)] }], { width: 50 }).lines;
  assert.deepEqual(lineTexts(lines, text), ["aabb", "ccdd"]);
  const [one, two] = lines.map((line) => line.decorations);
  assert.equal(one.length, 2);
  assert.equal(one[0].layer, "under");
  assert.equal(one[0].fill, "#ff0");
  // From the text's bottom (2 below) to its top (8 above), a point out.
  assert.equal(one[0].d, "M24 -3H46V9H24V-3Z");
  // The outline: closed on the left, where the text starts; open on the right.
  assert.equal(one[1].d, "M46 9H24V-3H46");
  assert.equal(two[1].d, "M-1 -3H21V9H-1");
  // Closed each line's part.
  // Over and under, a padding of its own.
  const taller = set(text, [{ start: 3, end: 8, modifiers: [use("highlight", { ...params, paddingY: 3 })] }], { width: 50 }).lines;
  assert.equal(taller[0].decorations[0].d, "M24 -5H46V11H24V-5Z");
  const closed = set(text, [{ start: 3, end: 8, modifiers: [use("highlight", { ...params, breaks: "close" })] }], { width: 50 }).lines;
  assert.equal(closed[0].decorations[1].d, "M24 -3H46V9H24V-3Z");
});

test("Highlight behind all the text: no line's fill covers another line's letters", () => {
  const text = "aa bb cc dd";
  const params = { shape: "both", padding: 1, paddingY: 4, color: "#ff0", outline: "#000", weight: 0.5, behind: "all" };
  const result = set(text, [{ start: 0, end: 11, modifiers: [use("highlight", params)] }], { width: 50 });
  assert.deepEqual(result.lines.map((line) => line.decorations.map((shape) => shape.layer)), [["back", undefined], ["back", undefined]]);
  // Both fills drawn before any letter; each outline after its line's letters, as before.
  const svg = render(result, null, createFrame(0, 0, 100, 100));
  const fills = [...svg.matchAll(/fill="#ff0"/g)].map((m) => m.index);
  const outlines = [...svg.matchAll(/stroke="#000"/g)].map((m) => m.index);
  const glyphs = [...svg.matchAll(/<use /g)].map((m) => m.index);
  assert.equal(fills.length, 2);
  assert.ok(Math.max(...fills) < Math.min(...glyphs), "the fills first");
  assert.ok(outlines.every((at) => at > Math.min(...glyphs)), "the outlines over the text");
  // Behind its line's text, the default: the second line's fill after the first line's letters.
  const plain = render(set(text, [{ start: 0, end: 11, modifiers: [use("highlight", { ...params, behind: "line" })] }], { width: 50 }), null, createFrame(0, 0, 100, 100));
  const plainFills = [...plain.matchAll(/fill="#ff0"/g)].map((m) => m.index);
  assert.ok(plainFills[1] > plain.indexOf("<use "));
});

test("Highlight's outline behind its line's text, or all the text, over the fill", () => {
  const text = "aa bb cc dd";
  const params = { shape: "both", padding: 1, color: "#ff0", outline: "#000", weight: 0.5 };
  const layers = (more) => set(text, [{ start: 0, end: 11, modifiers: [use("highlight", { ...params, ...more })] }], { width: 50 }).lines[0].decorations.map((shape) => shape.layer);
  assert.deepEqual(layers({}), ["under", undefined]);
  assert.deepEqual(layers({ outlineBehind: "line" }), ["under", "under"]);
  assert.deepEqual(layers({ behind: "all", outlineBehind: "all" }), ["back", "back"]);
});

test("A stroke behind the type: drawn before its line's glyphs, or before all of them; over its fill by default", () => {
  const text = "aa bb cc dd";
  const result = set(text, [], { width: 50 });
  const svgWith = (strokeBehind) => render(result, null, createFrame(0, 0, 100, 100), "", {
    paintOf: () => ({ fill: "#f00", stroke: "#00f", strokeWeight: 2, ...(strokeBehind ? { strokeBehind } : {}) }),
  });
  const uses = (svg) => [...svg.matchAll(/<use [^>]*>/g)].map((m) => m[0]);
  const strokeOnly = (tag) => tag.includes(`fill="none"`) && tag.includes(`stroke="#00f"`);
  const fillOnly = (tag) => tag.includes(`fill="#f00"`) && !tag.includes("stroke=");
  const counts = result.lines.map((each) => each.items.filter((item) => item.kind === "glyph").length);
  const total = counts[0] + counts[1];
  assert.equal(counts.length, 2);
  // Over: each glyph once, filled and stroked.
  const over = uses(svgWith(null));
  assert.equal(over.length, total);
  assert.ok(over.every((tag) => tag.includes(`fill="#f00"`) && tag.includes(`stroke="#00f"`)));
  // Behind its line's type: each line's four strokes, then its four fills.
  const line = uses(svgWith("line"));
  assert.deepEqual(line.map((tag) => (strokeOnly(tag) ? "s" : fillOnly(tag) ? "f" : "?")).join(""), counts.map((n) => "s".repeat(n) + "f".repeat(n)).join(""));
  // Behind all the type: all eight strokes first.
  const all = uses(svgWith("all"));
  assert.deepEqual(all.map((tag) => (strokeOnly(tag) ? "s" : fillOnly(tag) ? "f" : "?")).join(""), "s".repeat(total) + "f".repeat(total));
  // Round or bevelled corners; sharp (no attribute) by default, or for anything else.
  const joined = (strokeJoin) => uses(render(result, null, createFrame(0, 0, 100, 100), "", { paintOf: () => ({ stroke: "#00f", strokeJoin }) }))[0];
  assert.match(joined("round"), /stroke-linejoin="round"/);
  assert.match(joined("bevel"), /stroke-linejoin="bevel"/);
  assert.doesNotMatch(joined(undefined), /stroke-linejoin/);
  assert.doesNotMatch(joined("arcs"), /stroke-linejoin/);
  // Without a stroke, nothing's drawn apart.
  const none = render(result, null, createFrame(0, 0, 100, 100), "", { paintOf: () => ({ fill: "#f00", strokeBehind: "all" }) });
  assert.equal(uses(none).length, total);
});

test("Keep together: a break inside costs its penalty", () => {
  const text = "aa bb cc dd";
  assert.deepEqual(lineTexts(set(text, [], { width: 50 }).lines, text), ["aabb", "ccdd"]);
  const kept = set(text, [{ start: 3, end: 8, modifiers: [use("keep-together", { penalty: 10000 })] }], { width: 50 }).lines;
  assert.deepEqual(lineTexts(kept, text), ["aa", "bbcc", "dd"]);
});

test("Exempt from justification: its spaces stay at their width, the rest of the line takes it up", () => {
  const text = "aa bb cc dd";
  const style = { modifiers: [{ id: "justify", enabled: true, params: {} }] };
  const gaps = (line) => line.items.filter((item, k) => item.isSpace && line.items[k + 1]?.char >= 0)
    .map((item) => line.items[line.items.indexOf(item) + 1].x - item.x);
  const [plain] = set(text, [], { width: 80, style }).lines;
  near(gaps(plain)[0], gaps(plain)[1], "both spaces alike");
  const [exempt] = set(text, [{ start: 0, end: 5, modifiers: [use("exempt-from-justification")] }], { width: 80, style }).lines;
  const [first, second] = gaps(exempt);
  near(first, 5, "the exempt space");
  near(second, 15, "the other space");
});

test("Exempt from justification: its glyphs keep their width where the others scale", () => {
  const text = "aa bb cc dd eeeeeeeeeee";
  const style = { glyphScaling: { min: 1, desired: 1, max: 1.5 }, wordSpacing: { min: 1, desired: 1, max: 1 }, modifiers: [{ id: "justify", enabled: true, params: {} }] };
  const [line] = set(text, [{ start: 0, end: 5, modifiers: [use("exempt-from-justification")] }], { width: 110, style }).lines;
  const scales = line.items.filter((item) => item.char >= 0 && !item.isSpace).map((item) => [item.char, item.scaleX ?? 1]);
  for (const [char, scale] of scales) {
    assert.ok(Number.isFinite(scale), `glyph ${char}'s scale is a number`);
    if (char >= 11) continue; // the last line, not justified
    if (char < 5) near(scale, 1, `exempt glyph ${char}`);
    else assert.ok(scale > 1.01, `glyph ${char} scales`);
  }
});

test("Marks: over each letter, word or syllable, and between syllables with room made", () => {
  const text = "ab cd";
  const marked = (params, hyphenate) => set(text, [{ start: 0, end: 2, modifiers: [use("marks", params)] }], { hyphenate }).lines[0];
  // A dot a quarter of the size wide, a point over the text's top (8).
  const letters = marked({}).decorations;
  assert.deepEqual(letters.map((shape) => shape.d.split("A")[0]), ["M3.75 10.25", "M13.75 10.25"]);
  const words = marked({ at: "word", side: "under", mark: "bar" }).decorations;
  assert.ok(words.every((shape) => shape.layer === undefined), "over the text");
  assert.ok(marked({ at: "word", side: "under", mark: "bar", layer: "under" }).decorations.every((shape) => shape.layer === "under"), "or under it");
  assert.deepEqual(words.map(({ kind, x, y, width }) => ({ kind, x, y, width })), [{ kind: "rect", x: 7.5, y: -3.625, width: 5 }]);
  const text2 = marked({ mark: "text", text: "*", size: 50 }).decorations;
  assert.deepEqual(text2.map(({ kind, gid, size, x }) => ({ kind, gid, size, x })), [
    { kind: "glyph", gid: 42, size: 5, x: 2.5 }, { kind: "glyph", gid: 42, size: 5, x: 12.5 },
  ]);
  // Syllables: the hyphenator's points.
  const hyphenate = (t) => (t === text ? [1] : []);
  // Past the letters' ink, where the font can say: their tallest is 5 up here.
  const inked = { ...font, glyphInk: (gid) => ({ left: 0, right: 900, bottom: gid === 97 ? 0 : -100, top: gid === 97 ? 400 : 500 }) };
  const row = set(text, [{ start: 0, end: 2, modifiers: [use("marks", {})] }], { style: { font: inked } }).lines[0].decorations;
  assert.deepEqual(row.map((shape) => shape.d.split("A")[0]), ["M3.75 7.25", "M13.75 7.25"]);
  const syllables = marked({ at: "syllable" }, hyphenate).decorations;
  assert.equal(syllables.length, 2);
  const between = marked({ at: "between", mark: "dot", side: "inline" }, hyphenate);
  // Room for the dot (2.5) and a point either side: b moves to 14.5.
  near(between.items[1].x, 14.5, "b");
  assert.equal(between.decorations.length, 1);
  assert.ok(between.decorations[0].d.startsWith("M11 3.33"), between.decorations[0].d);
  // Hangul syllables, kanji and kana are syllables each, with no
  // hyphenator; a small kana goes with the one before.
  const count = (cjk) => set(cjk, [{ start: 0, end: cjk.length, modifiers: [use("marks", { at: "syllable" })] }]).lines[0].decorations.length;
  assert.equal(count("모든 인류"), 4);
  assert.equal(count("人類の尊厳"), 5);
  assert.equal(count("キャット"), 2);
  assert.equal(count("しんぶん"), 2);
  // As letters, each kana.
  assert.equal(set("しんぶん", [{ start: 0, end: 4, modifiers: [use("marks", { at: "letter" })] }]).lines[0].decorations.length, 4);
});

test("Ramp: a size from one value to another across the text", () => {
  const text = "abc d";
  const [line] = set(text, [{ start: 0, end: 3, modifiers: [use("ramp", { from: 10, to: 20, leading: "paragraph" })] }]).lines;
  assert.deepEqual(line.items.map((item) => item.size), [10, 15, 20, 10, 10]);
  const [words] = set("ab cd ef", [{ start: 0, end: 8, modifiers: [use("ramp", { from: 10, to: 30, each: "word", leading: "paragraph" })] }]).lines;
  assert.deepEqual(words.items.filter((item) => !item.isSpace).map((item) => item.size), [10, 10, 20, 20, 30, 30]);
  const axes = { wght: { min: 100, default: 400, max: 900 } };
  const [axis] = set("ab", [{ start: 0, end: 2, modifiers: [use("ramp", { property: "axis", axis: "wght", from: 100, to: 900 })] }],
    { style: { font: { ...font, axes } } }).lines;
  assert.deepEqual(axis.items.map((item) => item.variations?.wght), [100, 900]);
});

const glyphsOf = (line) => line.items.filter((item) => item.char >= 0 && item.kind !== "line-end");

test("Fit to width: scaled to it, or tracked between its letters", () => {
  const text = "ab cd";
  const [scaled] = set(text, [{ start: 0, end: 2, modifiers: [use("fit-to-width", { width: 40 })] }]).lines;
  assert.deepEqual(glyphsOf(scaled).map((item) => item.x), [0, 20, 40, 45, 55]);
  near(scaled.items[0].scaleX, 2, "a's scale");
  const [tracked] = set(text, [{ start: 0, end: 2, modifiers: [use("fit-to-width", { width: 30, by: "tracking" })] }]).lines;
  // 10 more between a and b, none after b.
  assert.deepEqual(glyphsOf(tracked).map((item) => item.x), [0, 20, 30, 35, 45]);
});

test("Sperrsatz: spaced between its letters, not after, and the spaces around it as much", () => {
  const text = "ab cd ef";
  const [line] = set(text, [{ start: 3, end: 5, modifiers: [use("sperrsatz", { spacing: 100 })] }]).lines;
  // A tenth of an em (1) after c, and on each space beside it.
  assert.deepEqual(glyphsOf(line).map((item) => item.x), [0, 10, 20, 26, 37, 47, 53, 63]);
  // Word spaces tracked too: each space beside it twice as much wider.
  const [both] = set(text, [{ start: 3, end: 5, modifiers: [use("sperrsatz", { spacing: 100, spaces: true })] }]).lines;
  assert.deepEqual(glyphsOf(both).map((item) => item.x), [0, 10, 20, 27, 38, 48, 55, 65]);
});

test("render: room for the meta overlay on the right, or without metaMargin the frame's margin", () => {
  const frame = createFrame(24, 24, 100, 100);
  const width = (svg) => Number(svg.match(/viewBox="0 0 ([\d.]+)/)[1]);
  assert.equal(width(render({ lines: [], items: [] }, null, frame)), 24 + 100 + 260);
  assert.equal(width(render({ lines: [], items: [] }, null, frame, "", { metaMargin: false })), 24 + 100 + 24);
});

test("Gradient, Color by place and Hide: paints on items, drawn over the text's own", () => {
  const [gradient] = set("abc d", [{ start: 0, end: 3, modifiers: [use("gradient", { from: "#000000", to: "#ffffff", along: "text" })] }]).lines;
  assert.deepEqual(gradient.items.map((item) => item.paint?.fill), ["#000000", "#808080", "#ffffff", undefined, undefined]);
  const svg = render({ lines: [gradient], items: [] }, null, createFrame(0, 0, 100, 100));
  assert.ok(svg.includes('fill="#808080"'), "drawn in its color");

  const text = "aa bb cc dd";
  const lines = set(text, [{ start: 0, end: 11, modifiers: [use("color-by-place", { place: "first-word", color: "#ff0000" })] }], { width: 50 }).lines;
  assert.deepEqual(lines.map((line) => line.items.filter((item) => item.paint).map((item) => text[item.char]).join("")), ["aa", "cc"]);
  const last = set(text, [{ start: 0, end: 11, modifiers: [use("color-by-place", { place: "last-word" })] }], { width: 50 }).lines;
  assert.deepEqual(last.map((line) => line.items.filter((item) => item.paint).map((item) => item.char)), [[3, 4], [9, 10]]);

  const [blank] = set("ab cd", [{ start: 0, end: 2, modifiers: [use("hide", { as: "blank", offset: 2, weight: 0.5 })] }]).lines;
  assert.deepEqual(blank.items.map((item) => item.paint?.fill ?? null), ["none", "none", null, null, null]);
  assert.deepEqual(blank.decorations.map(({ kind, x, y, width, height }) => ({ kind, x, y, width, height })), [{ kind: "rect", x: 0, y: -2.25, width: 20, height: 0.5 }]);
  const [redacted] = set("ab cd", [{ start: 0, end: 2, modifiers: [use("hide", { as: "redacted", padding: 0 })] }]).lines;
  assert.deepEqual(redacted.decorations.map(({ x, y, width, height }) => ({ x, y, width, height })), [{ x: 0, y: -2, width: 20, height: 10 }]);
});

test("Jitter: each letter turned and raised by the seed's amounts, the same each time", () => {
  const runs = [{ start: 0, end: 4, modifiers: [use("jitter", { rotate: 10, baseline: 2, seed: 7 })] }];
  const [line] = set("abcd", runs).lines;
  const turns = line.items.map((item) => item.paint.rotate);
  assert.ok(turns.every((turn) => Math.abs(turn) <= 10) && new Set(turns).size === 4, String(turns));
  assert.ok(line.items.every((item) => Math.abs(item.dy ?? 0) <= 2) && line.items.some((item) => item.dy), "raised");
  assert.deepEqual(set("abcd", runs).lines[0].items.map((item) => item.paint.rotate), turns);
  // Its place in the range: text typed before it doesn't change it.
  const moved = set("xyabcd", [{ ...runs[0], start: 2, end: 6 }]).lines[0].items.slice(2).map((item) => item.paint.rotate);
  assert.deepEqual(moved, turns);
  const svg = render({ lines: [line], items: [] }, null, createFrame(0, 0, 100, 100));
  assert.equal(svg.match(/ rotate\(-?[\d.]+ 5 0\)/g)?.length, 4, "each drawn turned about its middle");
});

test("Wave: each letter up or down a sine of where it is across the column; drawn moved, set as it was", () => {
  const text = "abcd efgh";
  const wave = (params) => set(text, [{ start: 0, end: 9, modifiers: [use("wave", { amplitude: 4, wavelength: 40, phase: 0, move: "letter", ...params })] }]).lines[0];
  const line = wave({});
  const letters = line.items.filter((item) => !item.isSpace);
  // Their middles at 5, 15, 25, ...: up by 4 sin(2π x / 40).
  for (const item of letters) near(item.paint.offsetY, 4 * Math.sin((2 * Math.PI * (item.x + 5)) / 40), text[item.char]);
  assert.ok(letters.every((item) => !item.paint.offsetX));
  // Set where it was.
  assert.deepEqual(line.items.map((item) => item.x), set(text, []).lines[0].items.map((item) => item.x));
  // A quarter turn on: the cosine.
  near(wave({ phase: 90 }).items[0].paint.offsetY, 4 * Math.cos((2 * Math.PI * 5) / 40), "phase");
  // Words as one, at their middles (20 and 75).
  const words = wave({ move: "word" }).items.filter((item) => !item.isSpace);
  assert.deepEqual([...new Set(words.map((item) => item.paint.offsetY))].map((y) => Math.round(y * 1000) / 1000),
    [20, 75].map((x) => Math.round(4 * Math.sin((2 * Math.PI * x) / 40) * 1000) / 1000));
  // Leaning with it: turned by its slope.
  const a = wave({ tilt: true }).items[0];
  near(a.paint.rotate, (Math.atan(4 * ((2 * Math.PI) / 40) * Math.cos((2 * Math.PI * 5) / 40)) * 180) / Math.PI, "tilt");
  // Drawn moved: 1 up from its baseline.
  const svg = render({ lines: [{ ...line, items: [{ ...letters[0], paint: { offsetX: 2, offsetY: 1 } }] }], items: [] }, null, createFrame(0, 0, 100, 100));
  assert.match(svg, new RegExp(`translate\\(2 ${line.baseline - 1}\\)`));
});

test("Wave: a Gaussian bell; normalized by a sine, each wave's and the span's; fitted, whole waves to a span's last letter", () => {
  const text = "abcdefgh";
  const base = { amplitude: 4, wavelength: 40, phase: 0, move: "letter" };
  const wave = (params, ranges = [{ start: 0, end: 8 }]) => set(text, ranges.map((range) => ({ ...range, modifiers: [use("wave", {
    ...base, ...params, ranges })] }))).lines[0].items.map((item) => item.paint?.offsetY ?? 0);
  const at = (x, params, span) => waveAt(x, { ...base, ...params }, span);
  // Bells: up from the baseline, its top at a wavelength's middle; letters' middles at 5, 15, ...
  near(at(20, { curve: "bell" }), 4, "its top");
  near(at(0, { curve: "bell", bellWidth: 17 }), 4 * Math.exp(-((0.5 / 0.17) ** 2) / 2), "its foot");
  assert.ok(at(10, { curve: "bell" }) < at(15, { curve: "bell" }) && at(25, { curve: "bell" }) < at(15, { curve: "bell" }) + 4);
  wave({ curve: "bell" }).forEach((y, k) => near(y, at(10 * k + 5, { curve: "bell" }), `bell, letter ${k}`));
  // Not normalized, a span's ends are where the wave is across the column: 5 and 75 differ.
  const loose = wave({ phase: 30 });
  assert.ok(Math.abs(loose[0] - loose[7]) > 0.1);
  // Normalized by a sine: each wave times a half sine over it, the whole times one over the
  // span, from the first letter's middle (5) to the last's (75): both ends on the baseline.
  for (const curve of ["sine", "bell"]) {
    const normalized = wave({ curve, normalize: "sine", phase: 30 });
    near(normalized[0], 0, `${curve} start`);
    near(normalized[7], 0, `${curve} end`);
    normalized.forEach((y, k) => {
      const x = 10 * k + 5;
      const u = (x / 40 + 30 / 360) % 1;
      near(y, at(x, { curve, phase: 30 }) * Math.sin(Math.PI * u) * Math.sin((Math.PI * (x - 5)) / 70), `${curve} letter ${k}`);
    });
    assert.ok(normalized.some((y) => Math.abs(y) > 0.5), curve);
  }
  // Fitted: from the first letter's middle, two waves of 35 to the last's (70 apart);
  // the ends at the same height, whatever the phase.
  for (const phase of [0, 30, 90]) {
    const fitted = wave({ fit: true, phase });
    near(fitted[0], fitted[7], `fitted ${phase}`);
    fitted.forEach((y, k) => near(y, at(10 * k, { wavelength: 35, phase }), `fitted ${phase} letter ${k}`));
  }
  // Each range its own span: abc (5 to 25) and fgh, normalized; d isn't in either.
  const two = wave({ normalize: "sine" }, [{ start: 0, end: 3 }, { start: 5, end: 8 }]);
  for (const k of [0, 2, 5, 7]) near(two[k], 0, `an end, ${k}`);
  assert.ok(Math.abs(two[1]) > 0 && Math.abs(two[6]) > 0);
  near(two[3], 0, "d, not in it");
  // Leaning with it: its slope, the height's change over a little way, normalized too.
  const leaning = set(text, [{ start: 0, end: 8, modifiers: [use("wave", { ...base, normalize: "sine", tilt: true, ranges: [{ start: 0, end: 8 }] })] }]).lines[0].items[3];
  const h = 1e-4;
  const span = { from: 5, to: 75 };
  const slope = (at(35 + h, { normalize: "sine" }, span) - at(35 - h, { normalize: "sine" }, span)) / (2 * h);
  assert.ok(Math.abs(leaning.paint.rotate - (Math.atan(slope) * 180) / Math.PI) < 1e-4);
});

test("A hyphen moves and turns with the letter before it (Wave, Tornado, Humane body)", () => {
  const text = "aaaa bbbbbb";
  const hyphenate = (t) => (t === text ? [8] : []);
  const style = { hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } };
  const runs = [{ start: 0, end: text.length, modifiers: [use("wave", { amplitude: 4, wavelength: 40, phase: 0, move: "letter", tilt: true })] }];
  const [line] = set(text, runs, { width: 85, hyphenate, style }).lines;
  const hyphen = line.items.at(-1);
  assert.equal(hyphen.char, -1, "the line ends with a hyphen");
  const paints = linePaints(line);
  const before = line.items.findLast((item) => item.char >= 0);
  assert.equal(paints.at(-1).offsetY, before.paint.offsetY);
  assert.equal(paints.at(-1).rotate, before.paint.rotate);
});

test("FlowType: each character's size, baseline, scale and skew along a curve or a line from one value to another, as the script works them out", () => {
  const text = "abcde";
  const flow = (params) => set(text, [{ start: 0, end: 5, modifiers: [use("flow-type", {
    shape: "curve", waves: 1, offset: 0, sizing: false, sizeFrom: 12, sizeTo: 24, baseline: 0, trackingFrom: 0, trackingTo: 0,
    scaleXFrom: 100, scaleXTo: 100, scaleYFrom: 100, scaleYTo: 100, skew: 0, ...params,
  })] }]).lines[0].items;
  // Half a wave over the text: from the first size to the second, along a cosine.
  const curve = flow({ sizing: true }).map((item) => item.size);
  [0, 1, 2, 3, 4].forEach((n, k) => near(curve[k], 12 + 12 * (1 - Math.cos((n * Math.PI) / 4)) / 2, `size ${n}`));
  // Along a line: evenly.
  assert.deepEqual(flow({ sizing: true, shape: "line" }).map((item) => item.size), [12, 15, 18, 21, 24]);
  // A whole wave: there and back.
  assert.deepEqual(flow({ sizing: true, shape: "line", waves: 2 }).map((item) => item.size), [12, 18, 24, 18, 12]);
  // A quarter wave on: from the middle.
  near(flow({ sizing: true, shape: "line", offset: 1 })[0].size, 18, "offset");
  // Baseline raised by up to the most; nothing else changed.
  const raised = flow({ baseline: 4, shape: "line" });
  assert.deepEqual(raised.map((item) => item.dy ?? 0), [0, 1, 2, 3, 4]);
  assert.ok(raised.every((item) => item.size === 10 && !item.paint));
  // Vertical scale and skew in their paint, skew along the whole cosine.
  const painted = flow({ scaleYFrom: 100, scaleYTo: 200, skew: 10, shape: "line" });
  assert.deepEqual(painted.map((item) => item.paint.verticalScale), [1, 1.25, 1.5, 1.75, 2]);
  near(painted[0].paint.skew, -10, "skew from -10");
  near(painted[4].paint.skew, 10, "to 10");
  // Horizontal scale over the text's own width.
  assert.deepEqual(flow({ scaleXFrom: 100, scaleXTo: 200, shape: "line" }).map((item) => item.width), [10, 12.5, 15, 17.5, 20]);
});

test("Monospace: each character in a cell of one width, centered in it, wider ones squeezed or all scaled to it", () => {
  // The stand-in shaper: letters 10 wide at size 10, spaces 5; "i" narrower here.
  const narrow = (segment, variations) => shape(segment, variations).map((item) => (segment.text[item.char] === "i"
    ? { ...item, width: item.width * 0.4 } : item));
  const text = "aib c";
  const mono = (params, run = {}) => compose({ paragraphs: [{
    text, runs: [{ ...run, start: 0, end: 5, modifiers: [use("monospace", { cell: "full", width: 60, align: "center", scale: "wider", ...params })] }],
    style: { font, fontSize: 10, leading: 12 },
  }] }, createFrame(0, 0, 1000, 1000), { shape: narrow, modifiers: registry }).lines[0];
  // A full em (10) each, the space too.
  const full = mono({});
  assert.deepEqual(full.items.map((item) => item.x), [0, 10, 20, 30, 40]);
  // i (4 wide) drawn 3 on, in its cell's middle; a fills its cell.
  near(full.items[1].dx, 3, "i centered");
  assert.ok(!full.items[0].dx, "a as it is");
  // At its start: not moved.
  assert.ok(mono({ align: "start" }).items.every((item) => !item.dx));
  // The text's own tracking after each cell (100: 1 at size 10), the
  // centering as it was.
  const tracked = mono({}, { tracking: 100 });
  assert.deepEqual(tracked.items.map((item) => item.x), [0, 11, 22, 33, 44]);
  near(tracked.items[1].dx, 3, "i still centered in its cell");
  // And with the cells at their starts.
  assert.deepEqual(mono({ align: "start" }, { tracking: 100 }).items.map((item) => item.x), [0, 11, 22, 33, 44]);
  // Half an em: the letters squeezed to 5, i and the space as they are.
  const half = mono({ cell: "half" });
  assert.deepEqual(half.items.map((item) => item.x), [0, 5, 10, 15, 20]);
  near(half.items[0].scaleX, 0.5, "a squeezed");
  // Not squeezed: in the same cells, wider than them, overlapping the next.
  const over = mono({ cell: "half", scale: "none" });
  assert.deepEqual(over.items.map((item) => item.x), [0, 5, 10, 15, 20]);
  assert.ok(over.items.every((item) => (item.scaleX ?? 1) === 1));
  // Every character scaled to its cell: i widened to 10 (2.5 times), not
  // moved; a as it is.
  const scaled = mono({ scale: "all" });
  assert.deepEqual(scaled.items.map((item) => item.x), [0, 10, 20, 30, 40]);
  near(scaled.items[1].scaleX, 2.5, "i widened");
  near(scaled.items[1].width, 10, "to the cell");
  assert.ok(!scaled.items[1].dx, "filling it, not moved");
  assert.equal(scaled.items[0].scaleX ?? 1, 1);
  // With tracking, scaled to the cell, the tracking after it.
  const both = mono({ scale: "all" }, { tracking: 100 });
  assert.deepEqual(both.items.map((item) => item.x), [0, 11, 22, 33, 44]);
  near(both.items[1].scaleX, 2.5, "i widened, not by the tracking");
  // The widest character's: a's 10.
  assert.deepEqual(mono({ cell: "widest" }).items.map((item) => item.x), [0, 10, 20, 30, 40]);
});

test("Tornado: each letter round a circle, a turn every wavelength across the column", () => {
  const text = "abcd";
  const [line] = set(text, [{ start: 0, end: 4, modifiers: [use("tornado", { radius: 3, wavelength: 20, phase: 0, move: "letter" })] }]).lines;
  for (const item of line.items) {
    const angle = (2 * Math.PI * (item.x + 5)) / 20;
    near(item.paint.offsetX, 3 * Math.sin(angle), "x");
    near(item.paint.offsetY, 3 * Math.cos(angle), "y");
    near(Math.hypot(item.paint.offsetX, item.paint.offsetY), 3, "on the circle");
  }
});

test("Humane title: each letter turned, skewed, raised, tracked and sized by the script's random amounts, the same each time", () => {
  const params = { rotate: 3, baseline: 1, tracking: 100, size: 2, seed: 4 };
  const runs = [{ start: 0, end: 4, modifiers: [use("humane-title", params)] }];
  const [line] = set("abcd", runs).lines;
  for (const item of line.items) {
    // From min up to max + 1, as the script's rand.
    assert.ok(item.paint.rotate >= -3 && item.paint.rotate < 4, `turn ${item.paint.rotate}`);
    assert.ok(item.paint.skew >= 0 && item.paint.skew < 1.1, `skew ${item.paint.skew}`);
    assert.ok(item.size >= 10 && item.size < 13, `size ${item.size}`);
  }
  assert.equal(new Set(line.items.map((item) => item.size)).size, 4, "each its own");
  assert.deepEqual(set("abcd", runs).lines[0].items.map((item) => item.paint.rotate), line.items.map((item) => item.paint.rotate));
  // Only its text.
  const [part] = set("abcd", [{ start: 2, end: 4, modifiers: [use("humane-title", params)] }]).lines;
  assert.ok(part.items.slice(0, 2).every((item) => !item.paint && item.size === 10));
});

test("Humane body: each line drawn on its own path, shifted, drifting down line by line, drooping to the frame's edge", () => {
  const text = "aaaa bbbb cccc dddd eeee ffff";
  const params = (more) => ({ droop: 15, shift: 5, drift: 3, follow: true, seed: 2, ...more });
  const lines = set(text, [{ start: 0, end: text.length, modifiers: [use("humane-body", params())] }], { width: 50 }).lines;
  const plain = set(text, [], { width: 50 }).lines;
  assert.ok(lines.length >= 3);
  // Set as it was.
  assert.deepEqual(lines.map((line) => line.items.map((item) => item.x)), plain.map((line) => line.items.map((item) => item.x)));
  for (const line of lines) {
    const letters = line.items.filter((item) => !item.isSpace);
    // One shift for the line, from -5 up to 6.
    assert.equal(new Set(letters.map((item) => item.paint.offsetX)).size, 1);
    assert.ok(letters[0].paint.offsetX >= -5 && letters[0].paint.offsetX < 6);
    // Lower toward its end, turned clockwise there, if it droops.
    const ys = letters.map((item) => item.paint.offsetY);
    for (let k = 1; k < ys.length; k++) assert.ok(ys[k] <= ys[k - 1] + 1e-9, `lower along the line: ${ys}`);
    assert.ok(letters.every((item) => (item.paint.rotate ?? 0) <= 0));
  }
  // Not following: not turned.
  const flat = set(text, [{ start: 0, end: text.length, modifiers: [use("humane-body", params({ follow: false }))] }], { width: 50 }).lines;
  assert.ok(flat.every((line) => line.items.every((item) => !item.paint?.rotate)));
});

test("Label: over its text's start, or centered on it, in a row over the line", () => {
  const text = "ab cd";
  const label = (params) => set(text, [{ start: 3, end: 5, modifiers: [use("label", { text: "C", size: 70, offset: 1, ...params })] }]).lines[0].decorations;
  // 7 wide; its baseline past the letters' top (8) by 1 and its descent (1.4).
  assert.deepEqual(label({}).map(({ kind, x, y, size }) => ({ kind, x, y: Math.round(y * 100) / 100, size })), [{ kind: "glyph", x: 25, y: 10.4, size: 7 }]);
  assert.equal(label({ align: "center" })[0].x, 31.5);
  // Only on the line its text starts on.
  const lines = set("aa bb cc dd", [{ start: 3, end: 8, modifiers: [use("label", {})] }], { width: 50 }).lines;
  assert.deepEqual(lines.map((line) => (line.decorations ?? []).length), [1, 0]);
});

test("Label: left or right of its text, on its baseline, with room made for it", () => {
  const beside = (text, start, end, side, style) => {
    const [line] = set(text, [{ start, end, modifiers: [use("label", { text: "C", size: 70, offset: 1, side })] }], { style }).lines;
    const x = Object.fromEntries(line.items.filter((item) => !item.isSpace).map((item) => [text[item.char], item.x]));
    return { x, label: line.decorations.map(({ x: at, y }) => [at, y]) };
  };
  // The word space before it wider by the label (7) and the distance (1).
  const left = beside("ab cd ef", 3, 5, "left");
  assert.deepEqual([left.x.c, left.x.e], [33, 58]);
  assert.deepEqual(left.label, [[25, 0]]);
  const right = beside("ab cd ef", 3, 5, "right");
  assert.deepEqual([right.x.c, right.x.e], [25, 58]);
  assert.deepEqual(right.label, [[46, 0]]);
  // Inside a word: a gap there.
  const inside = beside("abcdef", 2, 4, "right");
  assert.deepEqual([inside.x.d, inside.x.e], [30, 48]);
  assert.deepEqual(inside.label, [[41, 0]]);
});

test("Word rotate: its text turned as one about a point of it, spaces at its ends left out", () => {
  const text = "ab cd ef";
  const turn = (pivotX, pivotY, ranges = [{ start: 3, end: 6 }]) => set(text, ranges.map((range) => ({
    ...range, modifiers: [use("word-rotate", { angle: 15, pivotX, pivotY })],
  }))).lines[0];
  // c at 25, d at 35 to 45; the space after d doesn't count.
  const line = turn("center", "baseline");
  const about = (char) => line.items.find((item) => item.char === char).paint?.rotateAbout;
  assert.deepEqual(about(3), { angle: 15, x: 35, y: 0 });
  assert.deepEqual(about(4), { angle: 15, x: 35, y: 0 });
  assert.equal(about(6), undefined);
  assert.equal(about(0), undefined);
  const at = (pivotX, pivotY) => turn(pivotX, pivotY).items.find((item) => item.char === 3).paint.rotateAbout;
  assert.equal(at("left", "baseline").x, 25);
  assert.equal(at("right", "baseline").x, 45);
  // Halfway from the descent (2 below) to the ascent (8 above).
  assert.equal(at("center", "center").y, 3);
  // Drawn turned about that point, from the line's baseline.
  const svg = render({ lines: [line], items: [] }, null, createFrame(0, 0, 100, 100));
  const baseline = line.baseline;
  assert.ok(svg.includes(`rotate(-15 35 ${baseline})`), "turned about its middle on the baseline");
});
