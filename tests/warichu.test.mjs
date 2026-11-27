// Warichu (a run's text in lines of its own inside the line), small capitals
// and No Hyphenation: run attributes the engine sets. With a stand-in
// shaper: letters 10 wide at size 10, spaces 5, one item per character.

import { test } from "node:test";
import assert from "node:assert/strict";
import { compose, createFrame } from "../src/engine.js";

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

function set(text, runs, { width = 1000, hyphenate, style = {} } = {}) {
  const paragraph = { text, runs, style: { font, fontSize: 10, leading: 12, ...style } };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, width, 1000), { shape, hyphenate }).lines;
}
const at = (line, text) => Object.fromEntries(line.items.filter((item) => item.char >= 0 && !item.isSpace)
  .map((item) => [text[item.char], [item.x, Math.round((item.dy ?? 0) * 1000) / 1000]]));

test("Warichu: its text in two lines, balanced, as wide as the longer, in the middle of the text's em", () => {
  const text = "ab cdefgh ij";
  const [line] = set(text, [{ start: 3, end: 9, warichu: {} }]);
  // At half the size, 5 a letter: two lines of three, 15 wide.
  assert.deepEqual(at(line, text), {
    a: [0, 0], b: [10, 0], c: [25, 4], d: [30, 4], e: [35, 4], f: [25, -1], g: [30, -1], h: [35, -1], i: [45, 0], j: [55, 0],
  });
  assert.ok(line.items.filter((item) => item.warichu).every((item) => item.size === 5));
});

test("Warichu: in one line, smaller, in the middle of the text's em", () => {
  const text = "ab cdefgh ij";
  const [line] = set(text, [{ start: 3, end: 9, warichu: { lines: 1 } }]);
  // At half the size, 5 a letter, all in a row: 30 wide. Its em (5) in the
  // middle of the text's (from -2 to 8): its baseline 1.5 up.
  assert.deepEqual(at(line, text), {
    a: [0, 0], b: [10, 0], c: [25, 1.5], d: [30, 1.5], e: [35, 1.5], f: [40, 1.5], g: [45, 1.5], h: [50, 1.5], i: [60, 0], j: [70, 0],
  });
});

test("Warichu: its lines break where its text may, the longest as short as it can be", () => {
  const text = "x aa bbbb cc y";
  // Words 10, 20, 10 wide at half size, spaces 2.5: "aa bbbb" and "cc"
  // would be 32.5 wide; "aa" and "bbbb cc", 32.5; "aa bbbb" can't be
  // shorter, so the first that's 32.5 wide: 10 + 2.5 + 20 on top.
  const [line] = set(text, [{ start: 2, end: 12, warichu: { align: "start" } }]);
  const rows = {};
  for (const item of line.items.filter((item) => item.warichu && !item.isSpace)) (rows[item.dy] ??= []).push(text[item.char]);
  assert.deepEqual(Object.values(rows).map((row) => row.join("")).sort(), ["aabbbb", "cc"].sort());
  const y = line.items.find((item) => text[item.char] === "y");
  near(y.x, 15 + 32.5 + 5, "y after it");
  // Justified: the top line as wide as the longest, its last line flush to its start.
  const [three] = set("x aa bb cc dd y", [{ start: 2, end: 13, warichu: { lines: 3 } }]);
  assert.equal(new Set(three.items.filter((item) => item.warichu && !item.isSpace).map((item) => item.dy)).size, 3);
});

test("Warichu: across a line break, each part balanced on its own line, with the fewest characters at the break", () => {
  const text = "ab cdefghijklmnop qr";
  const runs = [{ start: 3, end: 17, warichu: { minBefore: 4, minAfter: 4 } }];
  const lines = set(text, runs, { width: 40 });
  assert.ok(lines.length >= 2, "it breaks");
  const parts = lines.map((line) => line.items.filter((item) => item.warichu).map((item) => text[item.char]).join(""));
  // Every part has at least four of its characters, and they're in order.
  assert.equal(parts.join(""), "cdefghijklmnop");
  for (const part of parts.filter(Boolean)) assert.ok(part.length >= 4, part);
  // Each line's part is in two rows.
  for (const line of lines) {
    const rows = new Set(line.items.filter((item) => item.warichu).map((item) => item.dy));
    assert.ok(rows.size <= 2);
  }
  // Nothing past the frame.
  for (const line of lines) for (const item of line.items) assert.ok(item.x + item.width <= 40 + 1e-6, `${text[item.char]} at ${item.x}`);
});

test("Warichu: right to left, its lines read from the right", () => {
  const text = "אב גדהו זח";
  const [line] = set(text, [{ start: 3, end: 7, warichu: {} }], { width: 100, style: { direction: "rtl" } });
  const x = (char) => line.items.find((item) => text[item.char] === char).x;
  assert.ok(x("ג") > x("ד"), "ג right of ד");
  assert.ok(x("ה") > x("ו"), "on the line below too");
  near(x("ג"), x("ה"), "lines start on the right alike");
});

test("Small caps: the font's, if it has them, else capitals at 70%", () => {
  const text = "Ab c";
  const [line] = set(text, [{ start: 0, end: 4, smallCaps: "small" }]);
  assert.deepEqual(line.items.map((item) => [String.fromCharCode(item.gid), item.size]), [["A", 10], ["B", 7], [" ", 10], ["C", 7]]);
  const [all] = set(text, [{ start: 0, end: 4, smallCaps: "all" }]);
  assert.deepEqual(all.items.filter((item) => !item.isSpace).map((item) => item.size), [7, 7, 7]);
  // A font that has smcp: its own, even where it ligates otherwise.
  const ligating = { ...font, hasFeature: (tag) => tag === "smcp" };
  const withSmcp = (segment, variations) => (segment.features.includes("smcp")
    ? shape(segment, variations).map((item) => ({ ...item, gid: item.gid + 1000 }))
    : shape(segment, variations).filter((item, k) => !(segment.text[k] === "i" && segment.text[k - 1] === "f")));
  const office = { text: "office", runs: [{ start: 0, end: 6, smallCaps: "small" }], style: { font: ligating, fontSize: 10, leading: 12 } };
  const [fonts] = compose({ paragraphs: [office] }, createFrame(0, 0, 1000, 1000), { shape: withSmcp }).lines;
  assert.ok(fonts.items.every((item) => item.gid > 1000 && item.size === 10), "the font's small caps");
  // Faux: capitals at 70% even so.
  const [faux] = compose({ paragraphs: [{ ...office, runs: [{ start: 0, end: 6, smallCaps: "faux" }] }] }, createFrame(0, 0, 1000, 1000), { shape: withSmcp }).lines;
  assert.ok(faux.items.every((item) => item.size === 7 && item.gid < 1000 && String.fromCharCode(item.gid) === String.fromCharCode(item.gid).toUpperCase()));
  // A font whose smcp changes its lowercase letters: its glyphs.
  const own = (segment, variations) => shape(segment, variations).map((item, k) => (segment.features.includes("smcp")
    && /[a-z]/.test(segment.text[k]) ? { ...item, gid: item.gid + 1000 } : item));
  const paragraph = { text, runs: [{ start: 0, end: 4, smallCaps: "small" }], style: { font, fontSize: 10, leading: 12 } };
  const [real] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 1000, 1000), { shape: own }).lines;
  assert.deepEqual(real.items.map((item) => item.gid), [65, 98 + 1000, 32, 99 + 1000]);
});

test("No Hyphenation: no break at a hyphenation point in its text", () => {
  const text = "aaaa bbbbbb";
  const hyphenate = (t) => (t === text ? [8] : []);
  const style = { hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } };
  const words = (lines) => lines.map((line) => line.items.filter((item) => item.char >= 0 && !item.isSpace).map((item) => text[item.char]).join(""));
  assert.deepEqual(words(set(text, [], { width: 85, hyphenate, style })), ["aaaabbb", "bbb"]);
  assert.deepEqual(words(set(text, [{ start: 5, end: 11, noHyphenation: true }], { width: 85, hyphenate, style })), ["aaaa", "bbbbbb"]);
});

test("Warichu: brackets at its ends as tall as its lines, outside them", () => {
  const text = "ab (cdefgh) ij";
  const [line] = set(text, [{ start: 3, end: 11, warichu: { lines: 3 } }]);
  const item = (char) => line.items.find((each) => text[each.char] === char);
  // Three lines at half size: 15 tall, so the brackets at 15, their em's
  // middle on the text's (3 up), lowered by (15 - 10) × 0.6 / 2.
  for (const bracket of ["(", ")"]) {
    assert.equal(item(bracket).size, 15);
    near(item(bracket).dy, -1.5, bracket);
    assert.equal(item(bracket).warichu, undefined);
  }
  assert.ok(item("(").x < item("c").x && item(")").x > item("h").x);
  // Off: they're its text.
  const [off] = set(text, [{ start: 3, end: 11, warichu: { brackets: false } }]);
  assert.equal(off.items.find((each) => text[each.char] === "(").size, 5);
});

test("Warichu: as a character style's modifier", async () => {
  const { default: warichu } = await import("../modifiers/warichu.js");
  const text = "ab cdefgh ij";
  const params = Object.fromEntries(Object.entries(warichu.params).map(([key, param]) => [key, param.default]));
  const paragraph = { text, runs: [{ start: 3, end: 9, modifiers: [{ id: "warichu", params }] }], style: { font, fontSize: 10, leading: 12 } };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 1000, 1000), { shape, modifiers: { warichu } }).lines;
  assert.deepEqual(at(line, text), at(set(text, [{ start: 3, end: 9, warichu: {} }])[0], text));
});

test("Warichu: one, however its text is split into runs (as Sperrsatz splits it)", async () => {
  const { default: sperrsatz } = await import("../modifiers/sperrsatz.js");
  const text = "ab cdefgh ij";
  const paragraph = {
    text, runs: [{ start: 3, end: 9, warichu: {}, modifiers: [{ id: "sperrsatz", params: { spacing: 100, ligatures: false } }] }],
    style: { font, fontSize: 10, leading: 12 },
  };
  const [line] = compose({ paragraphs: [paragraph] }, createFrame(0, 0, 1000, 1000), { shape, modifiers: { sperrsatz } }).lines;
  const rows = new Map();
  for (const item of line.items.filter((each) => each.warichu)) rows.set(item.dy, [...(rows.get(item.dy) ?? []), text[item.char]]);
  assert.deepEqual([...rows.values()].map((row) => row.join("")), ["cde", "fgh"]);
});

test("Warichu: its word spaces as the stack's glue makes them (Sperrsatz widens them)", async () => {
  const { default: sperrsatz } = await import("../modifiers/sperrsatz.js");
  const text = "x aa bb cc dd y";
  const set = (modifiers) => compose({ paragraphs: [{
    text, runs: [{ start: 2, end: 13, warichu: { align: "start" }, modifiers }], style: { font, fontSize: 10, leading: 12 },
  }] }, createFrame(0, 0, 1000, 1000), { shape, modifiers: { sperrsatz } }).lines[0];
  const x = (line, char) => line.items.find((item) => text[item.char] === char).x;
  // At half size: a 5 wide, a space 2.5; spaced 100/1000 em (0.5) after
  // each letter but a word's last, and its spaces wider by as much.
  const plain = set([]);
  near(x(plain, "b") - x(plain, "a"), 12.5, "plain");
  const spaced = set([{ id: "sperrsatz", params: { spacing: 100, ligatures: false } }]);
  near(x(spaced, "b") - x(spaced, "a"), 5 + 0.5 + 5 + 2.5 + 0.5, "spaced");
  assert.equal(new Set([x(spaced, "a"), x(spaced, "b")].map(() => spaced.items.find((item) => text[item.char] === "b").dy)).size, 1);
});

test("Warichu: room at its start and end, inside its brackets, at its ends only", () => {
  const text = "ab (cdefgh) ij";
  const x = (line, char) => line.items.find((item) => text[item.char] === char).x;
  const [plain] = set(text, [{ start: 3, end: 11, warichu: {} }]);
  const [padded] = set(text, [{ start: 3, end: 11, warichu: { paddingStart: 2, paddingEnd: 3 } }]);
  near(x(padded, "c") - x(padded, "("), x(plain, "c") - x(plain, "(") + 2, "after the opening bracket");
  near(x(padded, ")") - x(padded, "("), x(plain, ")") - x(plain, "(") + 5, "before the closing one");
  // Broken across lines, nothing at the break.
  const broken = "ab cdef ghij klmn opqr st";
  const lines = set(broken, [{ start: 3, end: 22, warichu: { paddingStart: 2, paddingEnd: 3 } }], { width: 50 });
  const xs = (line) => line.items.filter((item) => item.warichu && !item.isSpace).map((item) => item.x);
  assert.equal(lines.length, 2);
  near(Math.min(...xs(lines[0])), 25 + 2, "its start padded");
  near(Math.max(...xs(lines[0])) + 5, 27 + 20, "where it breaks, not");
  near(Math.min(...xs(lines[1])), 0, "the next line's start not");
  const s = lines[1].items.find((item) => broken[item.char] === "s");
  near(s.x, 20 + 3 + 5, "its end padded");
});

test("Warichu: its lines spread only where the stack lets them stretch (Exempt from justification holds them)", async () => {
  const { default: exempt } = await import("../modifiers/exempt-from-justification.js");
  const text = "x aa bb cccccc y";
  const set = (modifiers) => compose({ paragraphs: [{
    text, runs: [{ start: 2, end: 14, warichu: {}, modifiers }], style: { font, fontSize: 10, leading: 12 },
  }] }, createFrame(0, 0, 1000, 1000), { shape, modifiers: { "exempt-from-justification": exempt } }).lines[0];
  const x = (line, at) => line.items.find((item) => item.char === at).x;
  // "aa bb" (22.5) spread to "cccccc" (30) over its four gaps.
  const spread = set([]);
  near(x(spread, 6) - x(spread, 2), 22.5 - 5 + 7.5, "spread");
  const held = set([{ id: "exempt-from-justification", params: { spaces: true, letters: true } }]);
  near(x(held, 6) - x(held, 2), 22.5 - 5, "as it is");
  // Only its letters held: its word space takes it all.
  const spaces = set([{ id: "exempt-from-justification", params: { spaces: false, letters: true } }]);
  near(x(spaces, 3) - x(spaces, 2), 5, "letters as they are");
  near(x(spaces, 6) - x(spaces, 2), 22.5 - 5 + 7.5, "the space wider");
});
