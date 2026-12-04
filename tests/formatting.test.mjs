// The demo's local formatting (demo/formatting.js) and selecting on the page
// (demo/caret.js).

import { test } from "node:test";
import assert from "node:assert/strict";
import {
  basedOnChoices, boundaryAt, clearOverrides, clearStyles, directionPins, resolvedStyle, styleDepth, withoutBasedOn, engineLayout, flattened, followEdit, formatRange, formattingIn, formattingOf, MIXED, newStyle,
  normalized, pinDirections, runsIn, setAttribute, setModifier, setAxis, setModifierParam, setOwn, setStyle, styleLook, withoutStyle, withStyles,
} from "../demo/formatting.js";
import { caretAt, caretMap, hit, hitTest, lineAt, lineEdges, lineSide, moveHorizontally, junctionAt, moveVertically, selectionRects, wordAt } from "../demo/caret.js";
import { compose, createFrame } from "../src/engine.js";
import bidiFactory from "bidi-js";
import { bidiOf } from "../src/bidi.js";

const spans = (runs) => runs.map((run) => [run.start, run.end, { ...run.layout, ...run.paint }, run.modifiers.map((use) => use.id)]);

test("setting an attribute splits runs at the selection's ends; plain text gets a run", () => {
  let runs = setAttribute([], 2, 6, "layout", "tracking", 50);
  assert.deepEqual(spans(runs), [[2, 6, { tracking: 50 }, []]]);
  runs = setAttribute(runs, 4, 8, "paint", "fill", "#f00");
  assert.deepEqual(spans(runs), [
    [2, 4, { tracking: 50 }, []], [4, 6, { tracking: 50, fill: "#f00" }, []], [6, 8, { fill: "#f00" }, []],
  ]);
  // Taken off, the runs left plain go and the same ones join.
  runs = setAttribute(runs, 0, 10, "paint", "fill", undefined);
  assert.deepEqual(spans(runs), [[2, 6, { tracking: 50 }, []]]);
  assert.deepEqual(spans(setAttribute(runs, 6, 8, "layout", "tracking", 50)), [[2, 8, { tracking: 50 }, []]]);
  // Nothing selected, nothing changes.
  assert.equal(setAttribute(runs, 3, 3, "layout", "tracking", 1), runs);
});

test("the selection's formatting: each attribute's value, or mixed; the caret's is the character before", () => {
  const runs = normalized([
    { start: 0, end: 4, layout: { tracking: 50 }, paint: { fill: "#f00" }, modifiers: [{ id: "marks", params: { size: 30 } }] },
    { start: 4, end: 8, layout: { tracking: 50 }, paint: {}, modifiers: [] },
  ]);
  const both = formattingIn(runs, 2, 6);
  assert.equal(both.layout.tracking, 50);
  assert.equal(both.paint.fill, MIXED);
  assert.deepEqual(both.modifiers, [{ id: "marks", params: { size: 30 }, everywhere: false }]);
  // Over plain text too: what it has there is mixed.
  assert.equal(formattingIn(runs, 6, 10).layout.tracking, MIXED);
  assert.equal(formattingIn(runs, 3, 3).paint.fill, "#f00");
  assert.equal(formattingIn(runs, 0, 0).paint.fill, "#f00");
  assert.deepEqual(formattingIn(runs, 9, 9), { styles: {}, layout: {}, paint: {}, modifiers: [] });
});

test("modifiers: added over the selection, one setting changed across it, taken off", () => {
  let runs = setModifier([], 0, 4, "highlight", { color: "#ff0", padding: 1 });
  runs = setModifierParam(runs, 2, 6, "highlight", "padding", 3, { color: "#0f0", padding: 1 });
  assert.deepEqual(runs.map((run) => [run.start, run.end, run.modifiers[0].params]), [
    [0, 2, { color: "#ff0", padding: 1 }], [2, 4, { color: "#ff0", padding: 3 }], [4, 6, { color: "#0f0", padding: 3 }],
  ]);
  assert.deepEqual(setModifier(runs, 0, 6, "highlight", null), []);
});

test("edits: typing continues the run before, or the one after plain text; typing over a selection takes its formatting", () => {
  const runs = setAttribute([], 4, 8, "layout", "tracking", 50); // "abcdEFGHijkl"
  const old = "abcdEFGHijkl";
  // Typed at the run's end: it grows; at its start, after plain text: it
  // grows too.
  assert.deepEqual(spans(followEdit(runs, old, "abcdEFGHxxijkl")), [[4, 10, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcdxxEFGHijkl")), [[4, 10, { tracking: 50 }, []]]);
  // At the text's start, or a paragraph's, too.
  const first = setAttribute([], 0, 4, "layout", "tracking", 50);
  assert.deepEqual(spans(followEdit(first, old, "(abcdEFGHijkl")), [[0, 5, { tracking: 50 }, []]]);
  const second = setAttribute(setAttribute([], 0, 3, "paint", "fill", "#f00"), 3, 5, "layout", "tracking", 50);
  assert.deepEqual(spans(followEdit(second, "ab\ncd", "ab\n(cd")), [[0, 3, { fill: "#f00" }, []], [3, 6, { tracking: 50 }, []]]);
  // Not when it might have been typed a character earlier ("d" after
  // "abcd" or before "EFGH"), nor a new paragraph.
  assert.deepEqual(spans(followEdit(runs, old, "abcddEFGHijkl")), [[5, 9, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcd\nEFGHijkl")), [[5, 9, { tracking: 50 }, []]]);
  // After formatted text, as InDesign: the run before's.
  const next = setAttribute(runs, 0, 4, "paint", "fill", "#f00");
  assert.deepEqual(spans(followEdit(next, old, "abcdxEFGHijkl")), [[0, 5, { fill: "#f00" }, []], [5, 9, { tracking: 50 }, []]]);
  // Inside it, it grows; deleted, it shrinks, and goes when it's all gone.
  assert.deepEqual(spans(followEdit(runs, old, "abcdEFxxGHijkl")), [[4, 10, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcdEHijkl")), [[4, 6, { tracking: 50 }, []]]);
  assert.deepEqual(followEdit(runs, old, "abcdijkl"), []);
  // Typed over all of it: the new text has it.
  assert.deepEqual(spans(followEdit(runs, old, "abcdZijkl")), [[4, 5, { tracking: 50 }, []]]);
  // Over its end and past it: the new text has it, the rest is moved.
  const two = setAttribute(runs, 8, 10, "paint", "fill", "#f00");
  assert.deepEqual(spans(followEdit(two, old, "abcdEFZjkl")), [[4, 7, { tracking: 50 }, []], [7, 8, { fill: "#f00" }, []]]);
});

test("edits: where formatting changes, the caret's side says which run text typed there goes to", () => {
  const runs = setAttribute([], 4, 8, "layout", "tracking", 50); // "abcdEFGHijkl"
  const old = "abcdEFGHijkl";
  // Two places at each end; at its start, after plain text, it's the run
  // after's unless the caret's put before; at its end, the run before's.
  assert.equal(boundaryAt(runs, old, 4), "after");
  assert.equal(boundaryAt(runs, old, 8), "before");
  assert.equal(boundaryAt(runs, old, 6), null);
  assert.equal(boundaryAt(runs, old, 2), null);
  assert.deepEqual(spans(followEdit(runs, old, "abcdxEFGHijkl", { at: 4, side: "before" })), [[5, 9, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcdxEFGHijkl", { at: 4, side: "after" })), [[4, 9, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcdEFGHxijkl", { at: 8, side: "after" })), [[4, 8, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcdEFGHxijkl", { at: 8, side: "before" })), [[4, 9, { tracking: 50 }, []]]);
  // Where it was typed in a run of one letter: "d" typed before "EFGH" is
  // in it, with the caret there; without, it might be after "abcd".
  assert.deepEqual(spans(followEdit(runs, old, "abcddEFGHijkl", { at: 4, side: "after" })), [[4, 9, { tracking: 50 }, []]]);
  assert.deepEqual(spans(followEdit(runs, old, "abcddEFGHijkl", { at: 3, side: "after" })), [[5, 9, { tracking: 50 }, []]]);
  // A hint that isn't where the text was typed is left.
  assert.deepEqual(spans(followEdit(runs, old, "abcdEFGHijklx", { at: 4, side: "after" })), [[4, 8, { tracking: 50 }, []]]);
  // Two runs meeting: two places, the run before's first.
  const two = setAttribute(runs, 8, 10, "paint", "fill", "#f00");
  assert.equal(boundaryAt(two, old, 8), "before");
  assert.deepEqual(spans(followEdit(two, old, "abcdEFGHxijkl", { at: 8, side: "after" })), [[4, 8, { tracking: 50 }, []], [8, 11, { fill: "#f00" }, []]]);
});

test("runs over a paragraph, as the engine takes them, and paints", () => {
  let runs = setAttribute([], 2, 12, "layout", "tracking", 50);
  runs = setAttribute(runs, 8, 12, "paint", "fill", "#f00");
  runs = setModifier(runs, 2, 4, "marks", { size: 30 });
  assert.deepEqual(runsIn(runs, 6, 5), {
    runs: [{ start: 0, end: 2, tracking: 50 }, { start: 2, end: 5, tracking: 50 }],
    paints: [{ start: 2, end: 5, paint: { fill: "#f00" } }],
  });
  assert.deepEqual(runsIn(runs, 0, 6).runs[0], { start: 2, end: 4, tracking: 50, modifiers: [{ id: "marks", params: { size: 30 } }] });
});

test("overlapping character styles saved before become runs, a later one's settings winning", () => {
  const runs = flattened([
    { start: 0, end: 6, layout: { tracking: 50 }, paint: {}, modifiers: [{ id: "marks", params: { size: 30 } }] },
    { start: 4, end: 8, layout: { tracking: 10 }, paint: { fill: "#f00" }, modifiers: [{ id: "marks", params: { size: 40 } }] },
  ]);
  assert.deepEqual(runs.map((run) => [run.start, run.end, run.layout.tracking, run.modifiers[0].params.size]), [
    [0, 4, 50, 30], [4, 8, 10, 40],
  ]);
  assert.deepEqual(formatRange(runs, 0, 8, (run) => Object.assign(run, { layout: {}, paint: {}, modifiers: [] })), []);
});

// With a stand-in shaper: letters 10 wide, spaces 5, one item per character.
const font = { ascender: 0.8, descender: -0.2, upem: 1000, glyphPath: () => "M0 0Z" };
function shape(segment) {
  return [...segment.text].map((char, k) => ({
    kind: "glyph", gid: char.charCodeAt(0), char: k, font, size: 10, width: char === " " ? 5 : 10, ascent: 8, descent: 2, isSpace: char === " ", x: 0,
  }));
}
function mapOf(texts, width = 1000) {
  const story = { paragraphs: texts.map((text) => ({ text, style: { font, fontSize: 10, leading: 12 } })) };
  return caretMap(compose(story, createFrame(0, 0, width, 1000), { shape }), story);
}

test("the caret map: each line's items over the story's text, as drawn", () => {
  const map = mapOf(["ab cd", "", "ef"]);
  assert.equal(map.length, 3);
  assert.deepEqual(map[0].items.map(({ x, w, c, e }) => [x, w, c, e]), [[0, 10, 0, 1], [10, 10, 1, 2], [20, 5, 2, 3], [25, 10, 3, 4], [35, 10, 4, 5]]);
  // The empty paragraph: a place for the caret at its offset; the third starts after it.
  assert.equal(map[1].at, 6);
  assert.equal(map[2].items[0].c, 7);
});

test("hit testing: the nearer side of the glyph, on the nearest line; carets and selections drawn", () => {
  const map = mapOf(["ab cd", "", "ef"]);
  const { top, bottom } = map[0];
  const middle = (top + bottom) / 2;
  assert.equal(hitTest(map, 4, middle), 0);
  assert.equal(hitTest(map, 6, middle), 1);
  assert.equal(hitTest(map, 500, middle), 5); // past the line's end
  assert.equal(hitTest(map, -50, top - 100), 0); // above the first line
  assert.equal(hitTest(map, 3, (map[1].top + map[1].bottom) / 2), 6);
  assert.equal(hitTest(map, 16, map[2].bottom + 50), 9);
  assert.deepEqual(caretAt(map, 1), { x: 10, top, bottom });
  assert.deepEqual(caretAt(map, 5), { x: 45, top, bottom });
  assert.equal(caretAt(map, 6).x, 0);
  assert.deepEqual(selectionRects(map, 1, 4), [{ x: 10, top, width: 25, height: bottom - top }]);
  assert.equal(selectionRects(map, 3, 8).length, 2);
});

test("where the text's direction changes, two offsets in one place: Left and Right go from one to the other", () => {
  // Two right-to-left letters, drawn reversed, then "ab" left to right:
  // where they meet, at 20, the first letter's start (0) and a's (2).
  const map = [{ top: 0, bottom: 10, x0: 0, x1: 100, rtl: false, items: [
    { x: 0, w: 10, c: 1, e: 2, r: 1 }, { x: 10, w: 10, c: 0, e: 1, r: 1 }, { x: 20, w: 10, c: 2, e: 3, r: 0 }, { x: 30, w: 10, c: 3, e: 4, r: 0 },
  ] }];
  // Left from a's edge: the right-to-left letter's, there; then on.
  assert.deepEqual(moveHorizontally(map, 2, -1, { line: 0, x: 20 }), { offset: 0, line: 0, x: 20 });
  assert.deepEqual(moveHorizontally(map, 0, -1, { line: 0, x: 20 }), { offset: 1, line: 0, x: 10 });
  // Right from the letter's edge: a's, there; then on.
  assert.deepEqual(moveHorizontally(map, 0, 1, { line: 0, x: 20 }), { offset: 2, line: 0, x: 20 });
  assert.deepEqual(moveHorizontally(map, 2, 1, { line: 0, x: 20 }), { offset: 3, line: 0, x: 30 });
  // Arriving from the left, at the letter's edge first.
  assert.deepEqual(moveHorizontally(map, 1, 1, { line: 0, x: 10 }), { offset: 0, line: 0, x: 20 });
  // Which side it's on, and the way that text is written.
  assert.deepEqual(junctionAt(map, 0, 0, 20), { toward: -1, direction: -1 });
  assert.deepEqual(junctionAt(map, 2, 0, 20), { toward: 1, direction: 1 });
  assert.equal(junctionAt(map, 3, 0, 30), null);
  assert.equal(junctionAt(map, 1, 0, 10), null);
  // Justified, the letters apart: the two edges facing each other are
  // still one place.
  const spaced = [{ ...map[0], items: map[0].items.map((item) => (item.c >= 2 ? { ...item, x: item.x + 0.5 } : item)) }];
  assert.deepEqual(junctionAt(spaced, 0, 0, 20), { toward: -1, direction: -1 });
  assert.deepEqual(junctionAt(spaced, 2, 0, 20.5), { toward: 1, direction: 1 });
  assert.equal(junctionAt(spaced, 3, 0, 30.5), null);
  // Letter spacing tightened, the letters over each other: between two in
  // one direction, no change.
  const tight = [{ ...map[0], items: map[0].items.map((item) => (item.c === 3 ? { ...item, x: item.x - 0.5 } : item)) }];
  assert.equal(junctionAt(tight, 3, 0, 30), null);
  // At the line's end: nothing faces it.
  assert.equal(junctionAt(map, 4, 0, 40), null);
});

test("no junction inside a word in one direction, however its letters overlap", () => {
  // Four right-to-left letters, the third over the second by 2: at the
  // second's end (2), the nearest letter on its open side past TIGHT is
  // the fourth's start (3), but they're written the same way.
  const map = [{ top: 0, bottom: 10, x0: -10, x1: 40, rtl: true, items: [
    { x: 20, w: 10, c: 0, e: 1, r: 1 }, { x: 12, w: 8, c: 1, e: 2, r: 1 }, { x: 4, w: 10, c: 2, e: 3, r: 1 }, { x: -6, w: 10, c: 3, e: 4, r: 1 },
  ] }];
  assert.equal(junctionAt(map, 2, 0, 12), null);
});

test("hit testing right to left: a glyph's right half is before its character", () => {
  const map = [{ top: 0, bottom: 10, x0: 0, x1: 100, rtl: true, items: [{ x: 10, w: 10, c: 1, e: 2, r: 1 }, { x: 20, w: 10, c: 0, e: 1, r: 1 }] }];
  assert.equal(hitTest(map, 28, 5), 0);
  assert.equal(hitTest(map, 22, 5), 1);
  assert.equal(caretAt(map, 0).x, 30);
  assert.equal(caretAt(map, 2).x, 10);
  // A ligature over two characters: its middle is between them.
  const ligature = [{ top: 0, bottom: 10, x0: 0, x1: 100, rtl: false, items: [{ x: 0, w: 20, c: 0, e: 2, r: 0 }] }];
  assert.equal(hitTest(ligature, 9, 5), 1);
  assert.deepEqual(selectionRects(ligature, 1, 2).map((r) => [r.x, r.width]), [[10, 10]]);
});

test("Up and Down by the lines as drawn, at the same x; Home and End; a line's end, on it", () => {
  const text = "ab cd ef";
  const map = mapOf([text], 50);
  assert.equal(map.length, 2);
  const middle = (k) => (map[k].top + map[k].bottom) / 2;
  assert.deepEqual(moveVertically(map, 0, 1, 12), { offset: 7, line: 1, x: 10 });
  assert.deepEqual(moveVertically(map, 1, -1, 12), { offset: 1, line: 0, x: 10 });
  // Past the last line, the text's end; past the first, its start.
  assert.deepEqual(moveVertically(map, 1, 1, 12), { offset: 8, line: 1, x: 20 });
  assert.deepEqual(moveVertically(map, 0, -1, 12), { offset: 0, line: 0, x: 0 });
  // Home and End: the first line ends before the space it breaks at.
  assert.deepEqual(lineEdges(map, 0, text), { start: 0, end: 5 });
  assert.deepEqual(lineEdges(map, 1, text), { start: 6, end: 8 });
  // A line's end is the next line's start: drawn on the next line, unless
  // the caret was put on this one.
  assert.equal(lineAt(map, 6), 1);
  assert.equal(lineAt(map, 6, 0), 0);
  assert.equal(caretAt(map, 6).x, 0);
  assert.ok(caretAt(map, 6, 0).x > 40);
  assert.equal(lineAt(map, 3, 1), 0); // a hint for a line it can't be on is ignored
  const clicked = hit(map, 500, middle(0));
  assert.deepEqual(clicked, { offset: 6, line: 0, x: 50 });
  // Left and Right along the lines, and from one to the next: Right from
  // the first line's end (after its space) to the second's second place,
  // its start being the same offset; Left back, to before the space.
  assert.deepEqual(moveHorizontally(map, 4, 1), { offset: 5, line: 0, x: 45 });
  assert.deepEqual(moveHorizontally(map, 6, 1, { line: 0, x: 50 }), { offset: 7, line: 1, x: 10 });
  assert.deepEqual(moveHorizontally(map, 6, -1), { offset: 5, line: 0, x: 45 });
  assert.deepEqual(moveHorizontally(map, 0, -1), { offset: 0, line: 0, x: 0 });
  assert.deepEqual(moveHorizontally(map, 8, 1), { offset: 8, line: 1, x: 20 });
});

test("the caret map: a character's glyphs are one item, so the caret doesn't stop between them", () => {
  // ß set as two glyphs, S and S, and a mark on b, 0 wide: one place each.
  const twice = (segment) => shape(segment).flatMap((item) => (segment.text[item.char] === "ß"
    ? [item, { ...item, gid: 83 }] : segment.text[item.char] === "b" ? [item, { ...item, gid: 769, width: 0 }] : [item]));
  const story = { paragraphs: [{ text: "aßb", style: { font, fontSize: 10, leading: 12 } }] };
  const [line] = caretMap(compose(story, createFrame(0, 0, 1000, 1000), { shape: twice }), story);
  assert.deepEqual(line.items.map(({ x, w, c, e }) => [x, w, c, e]), [[0, 10, 0, 1], [10, 20, 1, 2], [30, 10, 2, 3]]);
  let at = { offset: 0, line: 0 };
  const offsets = [];
  for (let k = 0; k < 3; k++) offsets.push((at = moveHorizontally([line], at.offset, 1, at)).offset);
  assert.deepEqual(offsets, [1, 2, 3]);
});

test("Left and Right: one press a character, with letter spacing between glyphs", () => {
  const map = [{ top: 0, bottom: 10, x0: 0, x1: 100, rtl: false, items: [
    { x: 0, w: 10, c: 0, e: 1, r: 0 }, { x: 10.5, w: 10, c: 1, e: 2, r: 0 }, { x: 21, w: 10, c: 2, e: 3, r: 0 },
  ] }];
  let at = { offset: 0, line: 0 };
  const right = [];
  for (let k = 0; k < 3; k++) right.push((at = moveHorizontally(map, at.offset, 1, at)).offset);
  assert.deepEqual(right, [1, 2, 3]);
  const left = [];
  for (let k = 0; k < 3; k++) left.push((at = moveHorizontally(map, at.offset, -1, at)).offset);
  assert.deepEqual(left, [2, 1, 0]);
});

test("Cmd+Left and Cmd+Right: a line's left and right edge, as drawn", () => {
  // "ab DE " (DE right to left, drawn ED), wrapping after its space, then
  // a right-to-left line "FG".
  const map = [
    { top: 0, bottom: 10, x0: 0, x1: 100, rtl: false, items: [
      { x: 0, w: 10, c: 0, e: 1, r: 0 }, { x: 10, w: 10, c: 1, e: 2, r: 0 }, { x: 20, w: 5, c: 2, e: 3, r: 0 },
      { x: 25, w: 10, c: 4, e: 5, r: 1 }, { x: 35, w: 10, c: 3, e: 4, r: 1 }, { x: 45, w: 5, c: 5, e: 6, r: 0 },
    ] },
    { top: 10, bottom: 20, x0: 0, x1: 100, rtl: true, items: [
      { x: 90, w: 10, c: 6, e: 7, r: 1 }, { x: 80, w: 10, c: 7, e: 8, r: 1 },
    ] },
  ];
  const text = "ab DE FG";
  // Its right edge, right of D: the line's end there, before the wrapping
  // space (not before D).
  assert.deepEqual(lineSide(map, 0, 1, text), { offset: 5, line: 0, x: 45 });
  assert.deepEqual(lineSide(map, 0, -1, text), { offset: 0, line: 0, x: 0 });
  // Right to left: its end at the left.
  assert.deepEqual(lineSide(map, 1, -1, text), { offset: 8, line: 1, x: 80 });
  assert.deepEqual(lineSide(map, 1, 1, text), { offset: 6, line: 1, x: 100 });
});

test("Left and Right as drawn, in text in both directions", () => {
  // "abXY": ab left to right, XY right to left, drawn a b Y X.
  const map = [{ top: 0, bottom: 10, x0: 0, x1: 100, rtl: false, items: [
    { x: 0, w: 10, c: 0, e: 1, r: 0 }, { x: 10, w: 10, c: 1, e: 2, r: 0 },
    { x: 20, w: 10, c: 3, e: 4, r: 1 }, { x: 30, w: 10, c: 2, e: 3, r: 1 },
  ] }];
  const walk = (offset, direction, steps) => {
    const out = [];
    let at = { offset, line: 0, x: undefined };
    for (let k = 0; k < steps; k++) {
      at = moveHorizontally(map, at.offset, direction, at);
      out.push([at.offset, at.x]);
    }
    return out;
  };
  // Right: through ab, then into the right-to-left run from its left end:
  // after b (2) and before Y (4) are both at 20, b's first, then Y's (one
  // side, then the other, junctionAt); then X, and its end.
  assert.deepEqual(walk(0, 1, 6), [[1, 10], [2, 20], [4, 20], [3, 30], [2, 40], [2, 40]]);
  // Left from the end, back: X's left edge (3), Y's (4), b's there (2),
  // then a's.
  assert.deepEqual(walk(2, -1, 5).map(([offset]) => offset), [3, 4, 2, 1, 0]);
  // A caret put somewhere is drawn there, of the places its offset has.
  // Unplaced, it's before the character after it (X, at 40); put after b, it's there.
  assert.equal(caretAt(map, 2).x, 40);
  assert.equal(caretAt(map, 2, 0, 20).x, 20);
});

test("a word for a double click", () => {
  assert.deepEqual(wordAt("Call me Ishmael.", 9), { start: 8, end: 15 });
  assert.deepEqual(wordAt("Call me Ishmael.", 15), { start: 8, end: 15 });
  assert.deepEqual(wordAt("Call me Ishmael.", 4), { start: 0, end: 4 });
  assert.deepEqual(wordAt("a  b", 2), { start: 2, end: 3 });
});

test("runsIn: the OpenType settings as features, the underline's style in its paint", () => {
  const runs = [{
    start: 0, end: 4,
    layout: { noLigatures: true, figures: "tabular-oldstyle", stylisticSets: "1, 12, 30", slashedZero: true, tracking: 20 },
    paint: { underline: true, underlineStyle: "dotted", underlineSkipInk: true, underlineGap: "#eee", strikethroughStyle: "wavy" },
    modifiers: [],
  }];
  const { runs: [run], paints: [{ paint }] } = runsIn(runs, 0, 4);
  assert.deepEqual(run, { start: 0, end: 4, tracking: 20, features: ["-liga", "tnum", "onum", "ss01", "ss12", "zero"] });
  // A style for a strikethrough that isn't there is left out.
  assert.deepEqual(paint, { underline: { style: "dotted", gap: "#eee", skipInk: true } });
});

test("A warichu on the page: moved through in the order it reads, the caret and selection where it's drawn", () => {
  const sized = (segment) => [...segment.text].map((char, k) => ({
    kind: "glyph", gid: char.charCodeAt(0), char: k, font, size: segment.style.fontSize, isSpace: char === " ", x: 0,
    width: (char === " " ? 5 : 10) * segment.style.fontSize / 10, ascent: 0.8 * segment.style.fontSize, descent: 0.2 * segment.style.fontSize,
  }));
  const text = "ab cdef g";
  const story = { paragraphs: [{ text, runs: [{ start: 3, end: 7, warichu: {} }], style: { font, fontSize: 10, leading: 12 } }] };
  const map = caretMap(compose(story, createFrame(0, 0, 1000, 1000), { shape: sized }), story);
  // cd over ef, 10 wide from 25: in the map one after another, 2.5 each.
  const warichu = map[0].items.filter((item) => item.d);
  assert.deepEqual(warichu.map((item) => [item.c, item.x, item.w]), [[3, 25, 2.5], [4, 27.5, 2.5], [5, 30, 2.5], [6, 32.5, 2.5]]);
  assert.deepEqual(warichu.map((item) => item.d.x), [25, 30, 25, 30]);
  // Right goes through it one character at a time, in order.
  let at = { offset: 2, line: 0 };
  const offsets = [];
  for (let k = 0; k < 6; k++) offsets.push((at = moveHorizontally(map, at.offset, 1, at)).offset);
  assert.deepEqual(offsets, [3, 4, 5, 6, 7, 8]);
  // The caret before e: at the start of the lower line, as tall as it.
  const caret = caretAt(map, 5, 0);
  assert.equal(caret.x, 25);
  assert.ok(caret.top > map[0].top && caret.bottom - caret.top < map[0].bottom - map[0].top, JSON.stringify(caret));
  // Selecting d and e: a rectangle on each of its lines.
  const rects = selectionRects(map, 4, 6);
  assert.equal(rects.length, 2);
  assert.notEqual(rects[0].top, rects[1].top);
  // A click on the right half of f, on the lower line: after it.
  const f = warichu[3].d;
  assert.equal(hit(map, f.x + f.w * 0.75, (f.top + f.bottom) / 2).offset, 7);
  // Where it starts, two places: before it, after the space, as tall as
  // the line, its flag back toward the space; in it, before c, c's size.
  const before = caretAt(map, 3, 0, undefined, "before");
  assert.deepEqual(before, { x: 25, top: map[0].top, bottom: map[0].bottom, toward: -1 });
  const inside = caretAt(map, 3, 0, undefined, "after");
  assert.deepEqual([inside.x, inside.toward], [25, 1]);
  assert.ok(inside.bottom - inside.top < map[0].bottom - map[0].top, JSON.stringify(inside));
  // Where it ends: after f, its size; or before g, the line's.
  assert.deepEqual([caretAt(map, 7, 0, undefined, "before").toward, caretAt(map, 7, 0, undefined, "after").toward], [-1, 1]);
  assert.equal(caretAt(map, 7, 0, undefined, "after").top, map[0].top);
});

test("A warichu broken at a space: Left and Right go through the space, not back and forth over it", () => {
  const sized = (segment) => [...segment.text].map((char, k) => ({
    kind: "glyph", gid: char.charCodeAt(0), char: k, font, size: segment.style.fontSize, isSpace: char === " ", x: 0,
    width: (char === " " ? 5 : 10) * segment.style.fontSize / 10, ascent: 0.8 * segment.style.fontSize, descent: 0.2 * segment.style.fontSize,
  }));
  // cd over ef, the space between them at the upper line's end, no width.
  const text = "ab cd ef g";
  const story = { paragraphs: [{ text, runs: [{ start: 3, end: 8, warichu: {} }], style: { font, fontSize: 10, leading: 12 } }] };
  const map = caretMap(compose(story, createFrame(0, 0, 1000, 1000), { shape: sized }), story);
  assert.equal(map[0].items.find((item) => item.c === 5).w, 0);
  const walk = (offset, direction) => {
    let at = { offset, line: 0 };
    return Array.from({ length: 7 }, () => (at = moveHorizontally(map, at.offset, direction, at)).offset);
  };
  assert.deepEqual(walk(2, 1), [3, 4, 5, 6, 7, 8, 9]);
  assert.deepEqual(walk(9, -1), [8, 7, 6, 5, 4, 3, 2]);
});

test("character styles based on another: its formatting under theirs, following it; deleted, those based on it look as they did", () => {
  const uses = (style) => style.modifiers.map((use) => use.id);
  const styles = [
    { id: "cs1", name: "Emphasis", layout: { tracking: 20, allCaps: true }, paint: { fill: "#f00" }, modifiers: [{ id: "highlight", params: { padding: 1 } }] },
    { id: "cs2", name: "Strong emphasis", basedOn: "cs1", layout: { weight: 700, tracking: 50 }, paint: {}, modifiers: [] },
    { id: "cs3", name: "Loud", basedOn: "cs2", layout: {}, paint: { fill: "#00f" }, modifiers: [] },
  ];
  const loud = resolvedStyle(styles, styles[2]);
  assert.deepEqual(loud.layout, { tracking: 50, allCaps: true, weight: 700 });
  assert.deepEqual(loud.paint, { fill: "#00f" });
  assert.deepEqual(uses(loud), ["highlight"]);
  assert.equal(resolvedStyle(styles, styles[0]), styles[0]);
  assert.equal(styleDepth(styles, styles[2]), 2);
  // Text with it looks so; the panel's setting taken off over it is set plain.
  const runs = setStyle([], 0, 4, "cs3", true);
  const [look] = withStyles(runs, styles);
  assert.deepEqual([look.layout.tracking, look.layout.allCaps, look.paint.fill], [50, true, "#00f"]);
  assert.deepEqual(setOwn(runs, styles, 0, 4, "layout", "allCaps", false, false)[0].layout, { allCaps: false });
  // Emphasis changed: the others follow, where they don't set it themselves.
  const changed = styles.map((style) => (style.id === "cs1" ? { ...style, layout: { ...style.layout, allCaps: false, skew: 10 } } : style));
  assert.deepEqual([withStyles(runs, changed)[0].layout.allCaps, withStyles(runs, changed)[0].layout.skew], [false, 10]);
  // As a modifier's characterStyle param, as it looks.
  assert.equal(styleLook(styles, "cs3").tracking, 50);
  // Not based on itself, nor on one based on it; a loop doesn't hang.
  assert.deepEqual(basedOnChoices(styles, "cs2").map((style) => style.id), ["cs1"]);
  const looped = [{ id: "a", basedOn: "b", layout: { tracking: 1 }, paint: {}, modifiers: [] }, { id: "b", basedOn: "a", layout: { skew: 2 }, paint: {}, modifiers: [] }];
  assert.deepEqual(resolvedStyle(looped, looped[0]).layout, { skew: 2, tracking: 1 });
  // Strong emphasis deleted: Loud based on Emphasis, looking as it did; its text keeps its look too.
  const left = withoutBasedOn(styles, styles[1]);
  assert.deepEqual(left.map((style) => [style.id, style.basedOn ?? null]), [["cs1", null], ["cs3", "cs1"]]);
  assert.deepEqual(resolvedStyle(left, left[1]).layout, loud.layout);
  const strong = setStyle([], 0, 4, "cs2", true);
  const baked = withoutStyle(strong, styles[1], styles);
  assert.deepEqual([baked[0].styles, baked[0].layout], [undefined, { tracking: 50, allCaps: true, weight: 700 }]);
  // A copy keeps what it's based on.
  assert.equal(newStyle(styles, styles[2], "Loud copy").basedOn, "cs2");
  assert.equal("basedOn" in newStyle(styles, { layout: {}, paint: {}, modifiers: [] }), false);
});

const rules = bidiOf(bidiFactory());

test("directionPins: punctuation typed at the end of an English word in Arabic takes the caret's direction", () => {
  const old = "\u0641\u064A testing \u062C\u0645\u064A\u0639";
  const text = old.slice(0, 10) + "!" + old.slice(10);
  assert.deepEqual(directionPins([], old, text, 10, "ltr", rules, "rtl"), [{ start: 10, end: 11, direction: "ltr" }]);
  // With the caret toward the Arabic, the rules already put it there.
  assert.deepEqual(directionPins([], old, text, 10, "rtl", rules, "rtl"), []);
  // A space typed there too; the one after it keeps its direction anyway.
  const spaced = old.slice(0, 10) + " " + old.slice(10);
  assert.deepEqual(directionPins([], old, spaced, 10, "ltr", rules, "rtl"), [{ start: 10, end: 11, direction: "ltr" }]);
  // Already set in the caret's direction: nothing to do.
  const runs = [{ start: 10, end: 11, layout: { characterDirection: "ltr" }, paint: {}, modifiers: [] }];
  assert.deepEqual(directionPins(runs, old, text, 10, "ltr", rules, "rtl"), []);
  // At the paragraph's end, where rule L1 would put it at the line's end.
  assert.deepEqual(directionPins([], "\u062C\u0645\u064A\u0639 x", "\u062C\u0645\u064A\u0639 x ", 6, "ltr", rules, "rtl"), [{ start: 6, end: 7, direction: "ltr" }]);
  // Only its paragraph is looked at.
  assert.deepEqual(directionPins([], `abc\n${old}`, `abc\n${text}`, 14, "ltr", rules, "rtl"), [{ start: 14, end: 15, direction: "ltr" }]);
});

test("directionPins: a space next to typed letters keeps the direction it had", () => {
  const old = "\u0641\u064A testing";
  const text = "\u0641\u064Ax testing";
  // The space between x and testing would go left to right with them.
  assert.deepEqual(directionPins([], old, text, 2, "rtl", rules, "rtl"), [{ start: 3, end: 4, direction: "rtl" }]);
  // Brackets, as the rules pair them: "!" typed after English in brackets
  // in Arabic, where they're right to left, stays after it, inside them.
  assert.deepEqual(directionPins([], "\u0641\u064A (abc) \u062C", "\u0641\u064A (abc!) \u062C", 7, "ltr", rules, "rtl"), [{ start: 7, end: 8, direction: "ltr" }]);
});

test("directionPins: nothing in text of one direction, or for what isn't an insertion", () => {
  assert.deepEqual(directionPins([], "hello world", "hello, world", 5, "ltr", rules, "ltr"), []);
  assert.deepEqual(directionPins([], "hello world", "hello, world", 5, "rtl", rules, "auto"), [{ start: 5, end: 6, direction: "rtl" }]);
  assert.deepEqual(directionPins([], "hello world", "hello", 5, "ltr", rules, "ltr"), []);
  assert.deepEqual(directionPins([], "hello world", "jello, world", 5, "ltr", rules, "ltr"), []);
  assert.deepEqual(directionPins([], "hello world", "hello, world", 5, "ltr", null, "ltr"), []);
  // Punctuation in a number goes with its digits.
  assert.deepEqual(directionPins([], "\u0633 1000", "\u0633 1,000", 3, "rtl", rules, "ltr"), []);
  // After a number, as after a word.
  const old = "\u0641\u064A testing 123\u062C\u0645\u064A\u0639";
  assert.deepEqual(directionPins([], old, old.slice(0, 14) + "!" + old.slice(14), 14, "ltr", rules, "rtl"), [{ start: 14, end: 15, direction: "ltr" }]);
});

test("a run that only sets a direction pin doesn't take what's typed next to it; boundaryAt doesn't see it", () => {
  const pin = [{ start: 3, end: 4, layout: { directionPin: "ltr" }, paint: {}, modifiers: [] }];
  assert.equal(boundaryAt(pin, "abc! d", 4), null);
  assert.equal(boundaryAt(pin, "abc! d", 3), null);
  assert.deepEqual(followEdit(pin, "abc! d", "abc!x d", { at: 4, side: null }).map((run) => [run.start, run.end]), [[3, 4]]);
  assert.deepEqual(followEdit(pin, "abc! d", "abcx! d", { at: 3, side: null }).map((run) => [run.start, run.end]), [[4, 5]]);
  // With more set, as any run.
  const tracked = [{ start: 3, end: 4, layout: { directionPin: "ltr", tracking: 10 }, paint: {}, modifiers: [] }];
  assert.equal(boundaryAt(tracked, "abc! d", 4), "before");
  assert.deepEqual(followEdit(tracked, "abc! d", "abc!x d", { at: 4, side: null }).map((run) => [run.start, run.end]), [[3, 5]]);
  // The Character panel's direction is formatting like any other.
  const set = [{ start: 3, end: 4, layout: { characterDirection: "ltr" }, paint: {}, modifiers: [] }];
  assert.equal(boundaryAt(set, "abc! d", 4), "before");
  // To the engine, a pin is its characterDirection, unless it has its own.
  assert.deepEqual(engineLayout({ directionPin: "ltr" }), { characterDirection: "ltr" });
  assert.deepEqual(engineLayout({ characterDirection: "rtl", directionPin: "ltr" }), { characterDirection: "rtl" });
  assert.deepEqual(engineLayout({ directionPin: "ltr", characterDirection: "rtl" }), { characterDirection: "rtl" });
});

const pinsOf = (runs) => runs.filter((run) => run.layout.directionPin).map((run) => [run.start, run.end, run.layout.directionPin]);

test("pinDirections: pins set as directionPin; pasted, deleted and typed over text keeps the rest where it was", () => {
  const arabic = "\u0641\u064A testing \u062C\u0645\u064A\u0639";
  // Typed: "!" after testing, as the caret points.
  const typed = arabic.slice(0, 10) + "!" + arabic.slice(10);
  assert.deepEqual(pinsOf(pinDirections([], arabic, typed, 10, "ltr", rules, "rtl")), [[10, 11, "ltr"]]);
  // Pasted " more!" there: its "!" goes with "more", as the caret points;
  // its leading space is between two English words already.
  const pasted = arabic.slice(0, 10) + " more!" + arabic.slice(10);
  assert.deepEqual(pinsOf(pinDirections([], arabic, pasted, 10, "ltr", rules, "rtl")), [[15, 16, "ltr"]]);
  // Pasted Arabic with a comma in it: the rules decide inside it.
  const inside = "abc  def";
  const withArabic = "abc \u062C\u060C \u0645 def";
  assert.deepEqual(directionPins([], inside, withArabic, 4, "ltr", rules, "ltr"), []);
  // A letter typed: "x" after في; the space before testing would flip to
  // go with it, so it stays right to left. Deleted again, the pin goes.
  const before = "\u0641\u064A testing";
  const pinned = pinDirections([], before, "\u0641\u064Ax testing", 2, "rtl", rules, "rtl");
  assert.deepEqual(pinsOf(pinned), [[3, 4, "rtl"]]);
  const back = followEdit(pinned, "\u0641\u064Ax testing", before, { at: 3, side: null });
  assert.deepEqual(pinsOf(pinDirections(back, "\u0641\u064Ax testing", before, 3, "rtl", rules, "rtl")), []);
  // Typed over a selection: "testing" replaced by "x", no caret direction.
  const over = directionPins([], "\u0641\u064A testing \u062C", "\u0641\u064A x \u062C", null, null, rules, "rtl");
  assert.deepEqual(over, []);
});

test("pinDirections: a deletion that would flip a space pins it", () => {
  // In an English paragraph, "abc 123 جج": deleting "123" leaves the
  // space between abc and the Arabic, still left to right.
  const old = "abc \u062C\u062C def";
  const text = "abc \u062C\u062C";
  // The space before def took def's direction; with def gone it's at the
  // paragraph's end, nothing to flip: the left-to-right paragraph's.
  assert.deepEqual(directionPins([], old, text, null, null, rules, "ltr"), []);
  // In a right-to-left paragraph, "جج abc def" with "def" deleted: the
  // space after abc was between two English words, left to right; now it
  // ends the paragraph, and stays with abc.
  const rtlOld = "\u062C\u062C abc def";
  const rtlText = "\u062C\u062C abc ";
  assert.deepEqual(directionPins([], rtlOld, rtlText, null, null, rules, "rtl"), [{ start: 6, end: 7, direction: "ltr" }]);
});

test("pinDirections: a pin that changes nothing goes; what's typed takes no pin from its run", () => {
  const arabic = "\u0641\u064A testing \u062C\u0645\u064A\u0639";
  // A pin on the space before testing, right to left as the rules set it
  // anyway: an edit in its paragraph drops it.
  const stale = [{ start: 2, end: 3, layout: { directionPin: "rtl" }, paint: {}, modifiers: [] }];
  const typed = arabic.slice(0, 15) + "\u0639" ;
  assert.deepEqual(pinsOf(pinDirections(stale, arabic, typed + arabic.slice(15), 15, "rtl", rules, "rtl")), []);
  // Still needed, it stays: "!" pinned after testing, then a letter typed
  // elsewhere.
  const needed = [{ start: 10, end: 11, layout: { directionPin: "ltr" }, paint: {}, modifiers: [] }];
  const bang = arabic.slice(0, 10) + "!" + arabic.slice(10);
  assert.deepEqual(pinsOf(pinDirections(needed, bang, bang + "\u0639", 16, "rtl", rules, "rtl")), [[10, 11, "ltr"]]);
  // A run the pin is in doesn't pass it on to what's typed: "x" takes its
  // tracking, not its pin; and with "x" after it, "!" needs none.
  const tracked = [{ start: 10, end: 11, layout: { directionPin: "ltr", tracking: 10 }, paint: {}, modifiers: [] }];
  const grown = followEdit(tracked, bang, bang.slice(0, 11) + "x" + bang.slice(11), { at: 11, side: null });
  const out = pinDirections(grown, bang, bang.slice(0, 11) + "x" + bang.slice(11), 11, "ltr", rules, "rtl");
  assert.deepEqual(out.map((run) => [run.start, run.end, run.layout.directionPin ?? null, run.layout.tracking]), [[10, 12, null, 10]]);
  // The Character panel's direction isn't a pin: never dropped.
  const set = [{ start: 2, end: 3, layout: { characterDirection: "rtl" }, paint: {}, modifiers: [] }];
  assert.deepEqual(pinDirections(set, arabic, typed + arabic.slice(15), 15, "rtl", rules, "rtl")[0].layout, { characterDirection: "rtl" });
});

test("named character styles: text looks as its style, its own formatting over it", () => {
  const styles = [{ id: "cs1", name: "Bold", layout: { weight: 700, tracking: 20 }, paint: { fill: "#f00" }, modifiers: [{ id: "marks", params: { size: 30 } }] }];
  let runs = setStyle([], 2, 6, "cs1", true);
  assert.deepEqual(runs, [{ start: 2, end: 6, styles: ["cs1"], layout: {}, paint: {}, modifiers: [] }]);
  runs = setAttribute(runs, 4, 6, "layout", "tracking", 50);
  const looks = withStyles(runs, styles);
  assert.deepEqual(looks.map((run) => [run.start, run.end, run.layout]), [[2, 4, { weight: 700, tracking: 20 }], [4, 6, { weight: 700, tracking: 50 }]]);
  assert.deepEqual(looks[0].modifiers, [{ id: "marks", params: { size: 30 } }]);
  // The panel shows its styles: on all of it, or on some (mixed).
  assert.deepEqual(formattingIn(looks, 2, 6).styles, { cs1: true });
  assert.deepEqual(formattingIn(looks, 0, 6).styles, { cs1: MIXED });
  // The engine gets the looks: the weight as the wght axis.
  assert.deepEqual(runsIn(looks, 0, 10).runs[0].variations, { wght: 700 });
  // Where the style starts, the caret has two places.
  assert.equal(boundaryAt(runs, "abcdefghij", 2), "after");
  // Clear Overrides: the text's own formatting goes, its style stays.
  assert.deepEqual(clearOverrides(runs, 0, 10), [{ start: 2, end: 6, styles: ["cs1"], layout: {}, paint: {}, modifiers: [] }]);
  // A style taken off: its own formatting stays.
  assert.deepEqual(setStyle(runs, 0, 10, "cs1", false), [{ start: 4, end: 6, layout: { tracking: 50 }, paint: {}, modifiers: [] }]);
  // Clear Styles: all its styles go, stacked ones too, its own formatting stays; only over the selection.
  const stackedRuns = setStyle(runs, 0, 10, "cs2", true);
  assert.deepEqual(clearStyles(stackedRuns, 0, 10), [{ start: 4, end: 6, layout: { tracking: 50 }, paint: {}, modifiers: [] }]);
  assert.deepEqual(clearStyles(stackedRuns, 0, 3).map((run) => [run.start, run.end, run.styles]), [[3, 4, ["cs1", "cs2"]], [4, 6, ["cs1", "cs2"]], [6, 10, ["cs2"]]]);
  // Saved before styles stacked: one style, as a list of one.
  assert.deepEqual(normalized([{ start: 0, end: 2, style: "cs1", layout: {}, paint: {}, modifiers: [] }])[0].styles, ["cs1"]);
});

test("a setting taken off text with a style that sets it is set plain, so the style's doesn't show", () => {
  const styles = [{ id: "cs1", name: "Spaced", layout: { tracking: 20, allCaps: true }, paint: {}, modifiers: [] }];
  let runs = setStyle([], 0, 4, "cs1", true);
  runs = setOwn(runs, styles, 0, 2, "layout", "tracking", 0, 0);
  assert.equal(withStyles(runs, styles)[0].layout.tracking, 0);
  runs = setOwn(runs, styles, 0, 2, "layout", "allCaps", undefined, false);
  assert.equal(withStyles(runs, styles)[0].layout.allCaps, false);
  // One the style doesn't set: taken off.
  runs = setOwn(runs, styles, 0, 4, "paint", "fill", "#000000", "#000000");
  assert.ok(runs.every((run) => run.paint.fill === undefined));
  runs = setOwn(runs, styles, 0, 4, "paint", "fill", "#ff0000", "#000000");
  assert.ok(runs.every((run) => run.paint.fill === "#ff0000"));
});

test("a new style from the selection; a style deleted, its text keeps its look", () => {
  const runs = normalized([
    { start: 0, end: 4, layout: { tracking: 20, directionPin: "rtl" }, paint: { fill: "#f00" }, modifiers: [] },
    { start: 4, end: 6, layout: { tracking: 20 }, paint: {}, modifiers: [] },
  ]);
  // What all of it has alike, not a direction pin.
  const formatting = formattingOf(runs, 0, 6);
  assert.deepEqual(formatting, { layout: { tracking: 20 }, paint: {}, modifiers: [] });
  const style = newStyle([{ id: "cs1", name: "Style 1" }], formatting);
  assert.deepEqual([style.id, style.name], ["cs2", "Style 2"]);
  // Applied with its overrides cleared, its direction pin kept.
  const styled = clearOverrides(setStyle(runs, 0, 6, style.id, true), 0, 6);
  assert.deepEqual(styled.map((run) => [run.start, run.end, run.styles, run.layout]), [[0, 4, ["cs2"], { directionPin: "rtl" }], [4, 6, ["cs2"], {}]]);
  const gone = withoutStyle(styled, style);
  assert.deepEqual(gone.map((run) => [run.start, run.end, run.styles, run.layout]), [
    [0, 4, undefined, { tracking: 20, directionPin: "rtl" }], [4, 6, undefined, { tracking: 20 }],
  ]);
  // As a modifier's characterStyle param has it.
  assert.deepEqual(styleLook([{ ...style, layout: { font: "fonts/EBGaramond.ttf", weight: 600, swash: true } }], "cs2"),
    { font: "fonts/EBGaramond.ttf", variations: { wght: 600 }, features: ["swsh"], paint: {} });
  assert.equal(styleLook([style], "cs9"), null);
});

test("named styles stacked: the later in the list wins where two set the same; one taken off, the rest stay", () => {
  const styles = [
    { id: "cs1", name: "Caps", layout: { smallCaps: "all", tracking: 50 }, paint: {}, modifiers: [{ id: "marks", params: { size: 30 } }] },
    { id: "cs2", name: "Blue", layout: { tracking: 100 }, paint: { fill: "#00f" }, modifiers: [{ id: "marks", params: { size: 60 } }] },
  ];
  let runs = setStyle(setStyle([], 0, 6, "cs2", true), 2, 4, "cs1", true);
  assert.deepEqual(runs.map((run) => [run.start, run.end, run.styles]), [[0, 2, ["cs2"]], [2, 4, ["cs1", "cs2"]], [4, 6, ["cs2"]]]);
  const [, both] = withStyles(runs, styles);
  // Blue after Caps: its tracking and its marks' params.
  assert.deepEqual(both.layout, { smallCaps: "all", tracking: 100 });
  assert.deepEqual(both.paint, { fill: "#00f" });
  assert.deepEqual(both.modifiers, [{ id: "marks", params: { size: 60 } }]);
  // The list's order decides, not the order they were given in.
  assert.equal(withStyles(runs, [styles[1], styles[0]])[1].layout.tracking, 50);
  // The panel: Blue on all of it, Caps on some.
  assert.deepEqual(formattingIn(withStyles(runs, styles), 0, 6).styles, { cs2: true, cs1: MIXED });
  // Caps deleted: its small caps its text's own, not its tracking, which Blue sets after it.
  const gone = withoutStyle(runs, styles[0], styles);
  assert.deepEqual(gone.map((run) => [run.start, run.end, run.styles, run.layout]), [[0, 2, ["cs2"], {}], [2, 4, ["cs2"], { smallCaps: "all" }], [4, 6, ["cs2"], {}]]);
  // Taken off the middle: one run again.
  assert.deepEqual(setStyle(runs, 0, 6, "cs1", false).map((run) => [run.start, run.end, run.styles]), [[0, 6, ["cs2"]]]);
  // Set plain over the stack: where the later sets it.
  const plain = setOwn(runs, styles, 2, 4, "layout", "tracking", 0, 0);
  assert.equal(withStyles(plain, styles)[1].layout.tracking, 0);
});

test("a font's axis set on the selection, the others kept; with the weight, the engine's variations", () => {
  let runs = setAxis([], 0, 4, "wdth", 80);
  runs = setAxis(runs, 2, 6, "opsz", 12);
  assert.deepEqual(runs.map((run) => [run.start, run.end, run.layout.variations]), [
    [0, 2, { wdth: 80 }], [2, 4, { wdth: 80, opsz: 12 }], [4, 6, { opsz: 12 }],
  ]);
  runs = setAxis(runs, 0, 6, "opsz", undefined);
  assert.deepEqual(runs.map((run) => [run.start, run.end, run.layout.variations]), [[0, 4, { wdth: 80 }]]);
  assert.deepEqual(setAxis(runs, 0, 6, "wdth", undefined), []);
  // The weight its wght, over a wght among them.
  assert.deepEqual(engineLayout({ variations: { wdth: 80, wght: 300 }, weight: 700 }).variations, { wdth: 80, wght: 700 });
});
