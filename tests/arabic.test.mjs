// Arabic joining and kashida (plan-scripts.md, milestone C): arabic.js, and
// the engine with a stand-in shaper (letters 10 wide, spaces 5, one item per
// character, gid its code point).

import { test } from "node:test";
import assert from "node:assert/strict";
import { joiningGroup, joiningType, kashidaPoints } from "../src/arabic.js";
import { compose, createFrame, tatweelCopies } from "../src/engine.js";
import modifierList from "../modifiers/index.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const near = (actual, expected, what = "") => assert.ok(Math.abs(actual - expected) < 1e-6, `${what} ${actual} ≠ ${expected}`);
const right = (item) => item.x + (item.drawnWidth ?? item.width);
const points = (text) => kashidaPoints(text).map(({ char, priority }) => [text[char], priority]);

test("joining types and groups, from Unicode's ArabicShaping.txt", () => {
  assert.deepEqual(["ب", "ا", "ـ", "ء", "ّ", "‍", " ", "a"].map(joiningType), ["D", "R", "C", "U", "T", "T", "U", "U"]);
  assert.deepEqual(["س", "ش", "ى", "ة", "ک"].map(joiningGroup), ["SEEN", "SEEN", "YEH", "TEH_MARBUTA", "GAF"]);
  assert.equal(joiningGroup("ء"), null);
});

test("kashida points: the best join of each word by priority, the last of equals", () => {
  assert.deepEqual(points("سلام"), [["ل", 1]], "after seen");
  assert.deepEqual(points("محمد"), [["د", 2]], "before final dal");
  assert.deepEqual(points("كتاب"), [["ا", 3]], "before final alef");
  assert.deepEqual(points("بير"), [["ي", 4]], "before medial beh-like before reh");
  assert.deepEqual(points("حقوق"), [["و", 5]], "before final waw");
  assert.deepEqual(points("بيت"), [["ت", 6]], "any other join, the last");
  assert.deepEqual(points("الإنسان والسلام"), [["ا", 1], ["ل", 1]], "after the seen in each");
});

test("kashida points: never inside lam-alef, between letters that don't join, or outside Arabic", () => {
  assert.deepEqual(points("لا"), []);
  assert.deepEqual(points("دار"), [], "dal and reh join nothing after them");
  assert.deepEqual(points("Call me"), []);
  assert.deepEqual(points("a"), []);
});

test("kashida points: a join the font doesn't allow gives way to the word's next best", () => {
  // سلام: after seen (1) not allowed, then before alef is lam-alef, so none.
  // محمد: before final dal (2) not allowed, so the last of the others (6).
  const text = "سلام محمد";
  const notAt = (chars) => (char) => !chars.includes(char);
  const pts = (allowed) => kashidaPoints(text, allowed).map(({ char, priority }) => [char, priority]);
  assert.deepEqual(pts(), [[1, 1], [8, 2]]);
  assert.deepEqual(pts(notAt([1, 8])), [[7, 6]]);
  assert.deepEqual(pts(notAt([8, 7])), [[1, 1], [6, 6]]);
});

test("tatweel copies: as few as cover the gap, at their own width, overlapping evenly; one narrowed for a narrow gap", () => {
  assert.deepEqual(tatweelCopies(4, 10), [{ offset: 0, slot: 4, scaleX: 0.4 }]);
  assert.deepEqual(tatweelCopies(10, 10), [{ offset: 0, slot: 10, scaleX: 1 }]);
  const copies = tatweelCopies(25, 10);
  assert.equal(copies.length, 3);
  assert.ok(copies.every((c) => c.scaleX === 1));
  copies.forEach((c, k) => near(c.offset, k * 7.5));
  near(copies.reduce((sum, c) => sum + c.slot, 0), 25, "the slots tile the gap");
  near(copies.at(-1).offset + 10, 25, "the last ends at the gap's end");
});

test("kashida points: marks stay with their letter, so kashida goes after them", () => {
  const text = "لمّا";
  assert.deepEqual(kashidaPoints(text), [{ char: 3, priority: 3, start: 0, end: 4 }]); // after the shadda, before alef
});

function shape({ text }) {
  return [...text].map((char, k) => ({
    kind: "glyph", gid: char.codePointAt(0), char: k, font, size: 10, width: char === " " ? 5 : 10, ascent: 8, descent: 2,
    isSpace: char === " ", x: 0,
  }));
}

// A modifier in the stack, by id, with params, or as [id, its own params].
function set(text, { direction = "rtl", width = 100, modifiers = ["justify"], kashida = { enabled: true, max: 1 }, extra = {}, params = {}, ...style } = {}) {
  const use = (m) => (Array.isArray(m) ? { id: m[0], enabled: true, params: m[1] } : { id: m, enabled: true, params });
  const paragraphs = text.split("\n").map((t) => ({
    text: t,
    style: { font, fontSize: 10, leading: 12, direction, kashida, modifiers: modifiers.map(use), ...style },
  }));
  return compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape, modifiers: { ...registry, ...extra } }).lines;
}

// Six words with a kashida point each, 30 or 40 wide.
const TEXT = "سلام محمد كتاب بيت سلام محمد كتاب بيت سلام محمد";

test("justified with kashida, word spaces stay as they are and the kashidas fill the line", () => {
  const lines = set(TEXT, { width: 100 });
  const justified = lines.slice(0, -1);
  assert.ok(justified.some((line) => line.meta.kashida > 0));
  for (const line of justified) {
    const spaces = line.items.filter((item, k) => item.isSpace && k < line.items.length - 1);
    for (const space of spaces) near(space.drawnWidth ?? space.width, 5, "word space");
    const visible = line.items.filter((item) => !item.isSpace);
    near(Math.min(...visible.map((item) => item.x)), line.span.x0);
    near(Math.max(...visible.map(right)), line.span.x1);
  }
  const off = set(TEXT, { width: 100, kashida: { enabled: false } });
  assert.ok(off.some((line) => line.meta.wordSpace > 1.01), "without kashida, word spaces stretch");
  assert.ok(off.every((line) => line.meta.kashida === undefined));
});

test("the Kashida modifier turns kashida on, up to that many ems, with the paragraph's off", () => {
  const off = set(TEXT, { width: 100, kashida: { enabled: false } });
  const on = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 0.5 }], "justify"] });
  assert.ok(off.every((line) => line.meta.kashida === undefined), "off without it");
  assert.ok(on.some((line) => line.meta.kashida > 0), "on with it");
  const [first] = set("سلام محمد كتاب", { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 0.5 }], "justify"] });
  for (const item of first.items.filter((item) => item.kashida)) near(item.drawnWidth, 5, "at most 0.5 em");
  const alone = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: ["kashida"] });
  assert.ok(alone.every((line) => line.items.every((item) => !item.kashida)), "on its own, ragged");
});

test("the Kashida modifier with Soft justify, above it or below: kashida first, none on the last line", () => {
  const soft = (modifiers) => set(TEXT, { width: 100, kashida: { enabled: false }, modifiers });
  const above = soft([["kashida", { max: 1 }], ["soft-justify", { zone: 0 }]]);
  const below = soft([["soft-justify", { zone: 0 }], ["kashida", { max: 1 }]]);
  const without = soft([["soft-justify", { zone: 0 }]]);
  assert.ok(above.some((line) => line.meta.kashida > 0));
  assert.ok(without.every((line) => line.meta.kashida === undefined));
  for (const line of above.slice(0, -1)) {
    const spaces = line.items.filter((item, k) => item.isSpace && k < line.items.length - 1);
    if (line.meta.kashida > 0) for (const space of spaces) near(space.drawnWidth ?? space.width, 5, "word space");
  }
  assert.ok(above.at(-1).items.every((item) => !item.kashida), "last line");
  assert.equal(JSON.stringify(below.map((l) => l.items.map((i) => [i.x, i.drawnWidth]))), JSON.stringify(above.map((l) => l.items.map((i) => [i.x, i.drawnWidth]))));
});

test("a kashida narrower than a tatweel is one, narrowed to its gap; none on a last line or a ragged one", () => {
  const lines = set(TEXT, { width: 100 });
  const line = lines.find((l) => l.meta.kashida > 0);
  const k = line.items.findIndex((item) => item.kashida);
  const [before, tatweel, after] = line.items.slice(k - 1, k + 2);
  assert.equal(tatweel.gid, 0x0640);
  assert.equal(tatweel.char, -1);
  near(tatweel.scaleX, tatweel.drawnWidth / 10);
  // Right to left: the letter before is to the right, the one after to the left.
  near(right(tatweel), before.x);
  near(right(after), tatweel.x);
  assert.ok(lines.at(-1).items.every((item) => !item.kashida), "last line");
  assert.ok(set(TEXT, { modifiers: [] }).every((l) => l.items.every((item) => !item.kashida)), "ragged");
});

test("a narrowed tatweel keeps the ink past its advance, which reaches into the letter it joins, as wide", () => {
  // IBM Plex Sans Arabic's: 0.2 em (here 2) left of its advance, none right.
  font.glyphInk = (gid) => (gid === 0x0640 ? { left: -200, right: 1000 } : null);
  let lines;
  try {
    lines = set(TEXT, { width: 100 });
  } finally {
    delete font.glyphInk;
  }
  const tatweel = lines.flatMap((l) => l.items).find((item) => item.kashida);
  assert.ok(tatweel.drawnWidth < 10, "narrowed");
  const inkLeft = tatweel.x + tatweel.dx - 2 * tatweel.scaleX;
  const inkRight = tatweel.x + tatweel.dx + 10 * tatweel.scaleX;
  near(inkLeft, tatweel.x - 2, "left ink");
  near(inkRight, right(tatweel), "right ink");
});

test("a kashida wider than a tatweel is copies of it at its own width, filling the gap and never past it", () => {
  // One word on a line, 80 wide in 135: its kashida is 55, six tatweels 10
  // wide, overlapping. Each is drawn rightwards from its x, so whichever way
  // the text runs, none may reach past the gap's right end, into the letter
  // there.
  for (const direction of ["rtl", "ltr"]) {
    const [line] = set("سلامسلام سلامسلام", { width: 135, direction, kashida: { enabled: true, max: 10 } });
    const k = line.items.findIndex((item) => item.kashida);
    const copies = line.items.filter((item) => item.kashida);
    assert.equal(copies.length, 6, direction);
    assert.ok(copies.every((item) => item.scaleX === 1 && item.dx === undefined));
    const [before, after] = [line.items[k - 1], line.items[k + copies.length]];
    const [x0, x1] = direction === "rtl" ? [right(after), before.x] : [right(before), after.x];
    near(x1 - x0, 55, "the gap");
    near(copies.reduce((sum, item) => sum + item.drawnWidth, 0), 55, "the slots tile it");
    for (const item of copies) {
      assert.ok(item.x >= x0 - 1e-6 && item.x + item.width <= x1 + 1e-6, `${direction}: drawn inside the gap`);
    }
    // In the text's order: right to left, the first copy is the rightmost.
    const xs = copies.map((item) => item.x);
    assert.deepEqual(xs, [...xs].sort((a, b) => (direction === "rtl" ? b - a : a - b)), direction);
  }
});

test("a letter the shaper marks noTatweel takes no kashida: the word's next best join does", () => {
  // محمد's best is before its final dal; with dal marked, the last other join.
  const marking = (input) => shape(input).map((item) => (input.text[item.char] === "د" ? { ...item, noTatweel: true } : item));
  const paragraphs = [{ text: "محمد محمد محمد", style: { font, fontSize: 10, leading: 12, direction: "rtl", kashida: { enabled: true, max: 1 }, modifiers: [{ id: "justify", enabled: true, params: {} }] } }];
  const [line] = compose({ paragraphs }, createFrame(0, 0, 100, 1000), { checkFast: true, shape: marking, modifiers: registry }).lines;
  const before = line.items.map((item, k) => (item.kashida && !line.items[k - 1].kashida ? line.items[k - 1].char : null)).filter((c) => c !== null);
  assert.ok(before.length > 0);
  for (const char of before) assert.equal("محمد محمد"[char + 1], "م", "before the second meem, not the dal");
});

// A font that ligates fa and yeh, as Plex's rlig does في: one glyph, 15
// wide, that HarfBuzz lets no tatweel into. A typed tatweel parts them.
const FI = 0xfc31;
function ligating({ text }) {
  const chars = [...text];
  const out = [];
  for (let k = 0; k < chars.length; k++) {
    const [item] = shape({ text: chars[k] });
    if (chars[k] === "ف" && chars[k + 1] === "ي") out.push({ ...item, gid: FI, char: k, width: 15 }), k++;
    else out.push({ ...item, char: k });
  }
  return out;
}

function setLigating(text, ligatures, width = 70) {
  const paragraphs = [{
    text,
    style: {
      font, fontSize: 10, leading: 12, direction: "rtl", kashida: { enabled: false },
      modifiers: [{ id: "kashida", enabled: true, params: { max: 2, ligatures } }, { id: "justify", enabled: true, params: {} }],
    },
  }];
  return compose({ paragraphs }, createFrame(0, 0, width, 1000), { checkFast: true, shape: ligating, modifiers: registry }).lines;
}

const FI_TEXT = "في كتاب في سلام في محمد في بيت في";

test("Ligatures Keep: a ligature stays whole, and its word takes no kashida; the other words do", () => {
  const lines = setLigating(FI_TEXT, "keep");
  const items = lines.flatMap((line) => line.items);
  assert.equal(items.filter((item) => item.gid === FI).length, 5, "every في a ligature");
  assert.ok(items.some((item) => item.kashida), "kashida elsewhere");
  for (const line of lines) {
    line.items.forEach((item, k) => {
      if (item.gid !== FI) return;
      assert.ok(!line.items[k - 1]?.kashida && !line.items[k + 1]?.kashida, "none beside it");
    });
  }
});

test("Ligatures Break: every في is set as فـي, on every line, its tatweel growing from nothing", () => {
  const lines = setLigating(FI_TEXT, "break");
  const items = lines.flatMap((line) => line.items);
  assert.equal(items.filter((item) => item.gid === FI).length, 0, "no ligature left");
  let stretched = 0;
  for (const line of lines) {
    line.items.forEach((fa, k) => {
      if (fa.gid !== "ف".codePointAt(0)) return;
      const copies = [];
      let j = k + 1;
      while (line.items[j].kashida) copies.push(line.items[j++]);
      const yeh = line.items[j];
      assert.equal(yeh.gid, "ي".codePointAt(0));
      assert.equal(yeh.char, fa.char + 1, "its own char");
      near(fa.width, 10);
      near(yeh.width, 10, "the letters at their unligated widths");
      // Right to left: yeh to the left of fa, the tatweel between.
      const gap = fa.x - right(yeh);
      near(gap, copies.reduce((sum, item) => sum + item.drawnWidth, 0), "the gap is the tatweel's");
      if (gap > 0.01) stretched++;
    });
  }
  assert.ok(stretched > 0, "some stretched");
  const last = lines.at(-1).items;
  assert.ok(last.every((item) => !item.kashida), "the last line unstretched, its في unligated all the same");
});

// Each kashida gap on a line, its copies added up, in the text's order.
const gaps = (line) => {
  const out = [];
  line.items.forEach((item, k) => {
    if (!item.kashida) return;
    if (line.items[k - 1].kashida) out[out.length - 1] += item.drawnWidth;
    else out.push(item.drawnWidth);
  });
  return out;
};

test("Lengthen, Each line's last word: a line's kashida all in its last word that takes one, word spaces as they are", () => {
  for (const order of ["above", "below"]) {
    const kashida = ["kashida", { max: 1, lengthen: "line" }];
    const lines = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: order === "above" ? [kashida, "justify"] : ["justify", kashida] });
    // The same breaks as Every word: only where the stretch goes differs.
    const letters = (all) => all.map((line) => line.items.filter((item) => !item.kashida).length);
    assert.deepEqual(letters(lines), letters(set(TEXT, { width: 100 })), order);
    for (const line of lines.slice(0, -1)) {
      assert.equal(gaps(line).length, 1, order);
      const k = line.items.findIndex((item) => item.kashida);
      const later = line.items.slice(k + 1).filter((item) => !item.kashida && !item.isSpace).map((item) => item.char);
      const word = later.length > 0 && later.every((char, j) => j === 0 || char === later[j - 1] + 1);
      assert.ok(word, `${order}: in the line's last word`);
      for (const space of line.items.filter((item, j) => item.isSpace && j < line.items.length - 1)) near(space.drawnWidth ?? space.width, 5, "word space");
    }
    assert.ok(lines.some((line) => gaps(line)[0] > 10), "past Max");
    assert.ok(lines.at(-1).items.every((item) => !item.kashida), "the last line as Justify leaves it");
  }
});

test("Lengthen, Last line's last word: the last line filled by its last word; the others as Every word", () => {
  const every = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 1 }], "justify"] });
  for (const modifiers of [[["kashida", { max: 1, lengthen: "last" }], "justify"], ["justify", ["kashida", { max: 1, lengthen: "last" }]]]) {
    const lines = set(TEXT, { width: 100, kashida: { enabled: false }, modifiers });
    const strip = (line) => line.items.map((item) => [item.gid, item.x, item.drawnWidth]);
    assert.deepEqual(lines.slice(0, -1).map(strip), every.slice(0, -1).map(strip));
    const last = lines.at(-1);
    assert.deepEqual(gaps(last).length, 1);
    const visible = last.items.filter((item) => !item.isSpace);
    near(Math.min(...visible.map((item) => item.x)), last.span.x0);
    near(Math.max(...visible.map(right)), last.span.x1);
    const k = last.items.findIndex((item) => item.kashida);
    assert.ok(last.items.slice(k + 1).every((item) => !item.isSpace), "in the last word");
  }
  // A last line without a join to lengthen stays as Justify leaves it.
  const [only] = set("لا لا", { width: 100, kashida: { enabled: false }, modifiers: [["kashida", { max: 1, lengthen: "last" }], "justify"] });
  assert.ok(only.items.every((item) => !item.kashida));
  near(Math.max(...only.items.map(right)), 100, "flush right, as it was");
  near(Math.min(...only.items.map((item) => item.x)), 55);
});

test("kashida stretches up to its max, then word spaces take the rest", () => {
  // The first line, 85 wide naturally, justified to 100: two kashidas of at
  // most 5, then the word space.
  const [first] = set("سلام محمد كتاب", { width: 100, kashida: { enabled: true, max: 0.5 } });
  const kashidas = first.items.filter((item) => item.kashida);
  assert.equal(kashidas.length, 2);
  for (const item of kashidas) near(item.drawnWidth, 5, "each kashida at its max");
  near(first.meta.wordSpace, 2, "the space takes the rest");
});

test("hooks never see the tatweels; a right-to-left line with kashida is the left-to-right one mirrored", () => {
  const seen = [];
  const spy = { id: "spy", paragraphEnd: (lines) => { seen.push(lines.some((l) => l.items.some((item) => item.kashida))); } };
  set(TEXT, { modifiers: ["justify", "spy"], extra: { spy } });
  assert.deepEqual(seen, [false]);
  const rtl = set(TEXT, { direction: "rtl" });
  const ltr = set(TEXT, { direction: "ltr" });
  rtl.forEach((line, l) => {
    assert.equal(line.items.length, ltr[l].items.length);
    line.items.forEach((item, k) => near(item.x, 100 - right(ltr[l].items[k]), `line ${l} item ${k}`));
  });
});

test("the paragraph composer stays bounded when kashida lets every line stretch far", () => {
  // With room to stretch, every line from a break is within tolerance, and
  // nodes reaching a break with different line numbers multiplied until the
  // demo ran out of memory. At most 8 go on from each break.
  let setups = 0;
  const count = { id: "count", lineSpan: () => { setups++; } };
  const text = Array(30).fill(TEXT).join(" ");
  const breaks = text.split(" ").length;
  const lines = set(text, { width: 100, composer: "paragraph", kashida: { enabled: true, max: 20 }, modifiers: ["justify", "count"], extra: { count } });
  assert.ok(lines.length > 50);
  assert.ok(setups <= 8 * breaks, `${setups} line setups for ${breaks} breaks`);
});

test("nodes at one break share their tentative lines, unless a hook reads the line's number", () => {
  // A hook that only reads ctx.lineIndex changes nothing in the lines, but
  // stops the sharing, so lines are tried (pins runs) once a node.
  const run = (reads) => {
    let evaluations = 0;
    const count = { id: "count", pins: (line, ctx) => { evaluations++; if (reads) void ctx.lineIndex; return []; } };
    const text = Array(30).fill(TEXT).join(" ");
    const lines = set(text, { width: 100, composer: "paragraph", kashida: { enabled: true, max: 20 }, modifiers: ["justify", "count"], extra: { count } });
    return { evaluations, lines: lines.map((line) => [line.baseline, line.items.map((item) => [item.char, item.x])]) };
  };
  const shared = run(false);
  const apart = run(true);
  assert.deepEqual(shared.lines, apart.lines);
  assert.ok(shared.evaluations * 2 < apart.evaluations, `${shared.evaluations} shared, ${apart.evaluations} apart`);
});

test("Direction sets the paragraph's direction, over its style's", () => {
  const xs = (lines) => lines.map((line) => line.items.map((item) => item.x));
  const rtl = set("سلام محمد", { direction: "rtl", modifiers: [] });
  const ltr = set("سلام محمد", { direction: "ltr", modifiers: [] });
  assert.notDeepEqual(xs(rtl), xs(ltr));
  assert.deepEqual(xs(set("سلام محمد", { direction: "ltr", modifiers: ["paragraph-direction"], params: { direction: "rtl" } })), xs(rtl));
  assert.deepEqual(xs(set("سلام محمد", { direction: "rtl", modifiers: ["paragraph-direction"], params: { direction: "ltr" } })), xs(ltr));
  assert.deepEqual(xs(set("سلام محمد", { direction: "ltr", modifiers: ["paragraph-direction"], params: { direction: "auto" } })), xs(rtl), "auto, from its first letter");
});
