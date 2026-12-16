// The demo's named paragraph styles (demo/paragraph-styles.js).

import { test } from "node:test";
import assert from "node:assert/strict";
import {
  basedOnChoices, controlsOf, depthOf, engineStyleOf, followParagraphs, newParagraphStyle, ownControls, paragraphsIn, stackOf, withoutParagraphStyle,
} from "../demo/paragraph-styles.js";

test("paragraph styles follow edits: a split keeps the style in both halves, a join the first's", () => {
  const old = "Title\nBody one\nBody two";
  const ids = ["h", "b", "b2"];
  // Return in the title.
  assert.deepEqual(followParagraphs(ids, old, "Ti\ntle\nBody one\nBody two", 2), ["h", "h", "b", "b2"]);
  // Return at the end of the title, as typed there.
  assert.deepEqual(followParagraphs(ids, old, "Title\n\nBody one\nBody two", 5), ["h", "h", "b", "b2"]);
  // The title joined with the paragraph after it.
  assert.deepEqual(followParagraphs(ids, old, "TitleBody one\nBody two"), ["h", "b2"]);
  // Two paragraph ends deleted together, text pasted over them.
  assert.deepEqual(followParagraphs(ids, old, "Tixo"), ["h"]);
  // Typing in a paragraph changes nothing; missing ids are null.
  assert.deepEqual(followParagraphs(["h"], old, "Title!\nBody one\nBody two", 5), ["h", null, null]);
  // Pasted paragraphs take the style of the one pasted into.
  assert.deepEqual(followParagraphs(ids, old, "Title\nBody\na\nb one\nBody two", 10), ["h", "b", "b", "b", "b2"]);
});

test("the paragraphs a selection is in", () => {
  const text = "ab\ncd\nef";
  assert.deepEqual(paragraphsIn(text, 0, 0), { first: 0, last: 0 });
  assert.deepEqual(paragraphsIn(text, 3, 3), { first: 1, last: 1 });
  assert.deepEqual(paragraphsIn(text, 1, 7), { first: 0, last: 2 });
  // At a paragraph's end: in it.
  assert.deepEqual(paragraphsIn(text, 2, 2), { first: 0, last: 0 });
});

test("a new paragraph style is based on the one given: an id and name not taken, nothing of its own", () => {
  const styles = [{ id: "ps0", name: "Basic Paragraph" }, { id: "ps1", name: "Paragraph Style 1" }];
  const style = newParagraphStyle(styles, "ps0");
  assert.deepEqual(style, { id: "ps2", name: "Paragraph Style 2", basedOn: "ps0", controls: {}, stack: null });
  assert.equal(newParagraphStyle(styles, null, "Heading").name, "Heading");
});

test("based on: a style looks as the one it's based on, under its own settings, and follows it; its stack too", () => {
  const stack = [{ id: "justify", enabled: true, params: {} }];
  const styles = [
    { id: "body", name: "Body", basedOn: null, controls: { fontSize: 10, leading: 12, direction: "ltr" }, stack },
    { id: "head", name: "Head", basedOn: "body", controls: { fontSize: 18 }, stack: null },
    { id: "sub", name: "Sub", basedOn: "head", controls: { leading: 20 }, stack: [] },
  ];
  assert.deepEqual(controlsOf(styles, "sub", { indentLeft: 0 }), { indentLeft: 0, fontSize: 18, leading: 20, direction: "ltr" });
  assert.equal(stackOf(styles, "head"), stack);
  assert.deepEqual(stackOf(styles, "sub"), []);
  assert.equal(depthOf(styles, "sub"), 2);
  // Body changed: Head and Sub follow, where they don't have their own.
  styles[0].controls.direction = "rtl";
  assert.equal(controlsOf(styles, "sub").direction, "rtl");
  // Its own: what differs from the one it's based on, or all for none.
  assert.deepEqual(ownControls({ fontSize: 18, leading: 12, listTab: null }, { fontSize: 10, leading: 12, listTab: null }), { fontSize: 18 });
  assert.deepEqual(ownControls({ fontSize: 18 }, null), { fontSize: 18 });
  // Not on itself, nor on one based on it.
  assert.deepEqual(basedOnChoices(styles, "head").map((style) => style.id), ["body"]);
  assert.deepEqual(basedOnChoices(styles, "body").map((style) => style.id), []);
  // A loop, from settings saved some other way, doesn't hang.
  const looped = [{ id: "a", basedOn: "b", controls: { x: 1 } }, { id: "b", basedOn: "a", controls: { y: 2 } }];
  assert.deepEqual(controlsOf(looped, "a"), { x: 1, y: 2 });
  // Deleted: those based on it are based on the one it was, looking as they did.
  const without = withoutParagraphStyle(styles, "head");
  assert.deepEqual(without.map((style) => style.id), ["body", "sub"]);
  assert.equal(without[1].basedOn, "body");
  assert.deepEqual(controlsOf(without, "sub"), controlsOf(styles, "sub"));
  const rootless = withoutParagraphStyle(styles, "body");
  assert.equal(rootless[0].basedOn, null);
  assert.deepEqual(controlsOf(rootless, "head"), controlsOf(styles, "head"));
  assert.equal(stackOf(rootless, "head"), stack);
});

test("the engine's paragraph style from a style's controls", () => {
  const controls = {
    bundledFont: "fonts/NotoSerifJP-wght.ttf", fontSize: 18, leading: 22, autoLeading: false, direction: "rtl", language: " ar ", features: "onum, -liga",
    wordSpaceMin: 80, wordSpaceDesired: 100, wordSpaceMax: 150, letterSpaceMin: 0, letterSpaceDesired: 0, letterSpaceMax: 5,
    glyphScaleMin: 100, glyphScaleDesired: 100, glyphScaleMax: 100, widthAxis: false, wdthMin: null, wdthDesired: null, wdthMax: null,
    singleWord: "center", indentLeft: 10, indentRight: null, indentFirstLine: -10, indentLastLineRight: 0,
    composer: "single-line", tolerance: 200, hyphenate: true, hyphenMinWord: 5, hyphenMinBefore: 2, hyphenMinAfter: 2, hyphenLimit: 3,
    hyphenPenalty: 50, hyphenWeight: "7", hyphenCapitalized: false, hyphenLastWord: true, hyphenZone: 0,
    tabStops: "36, 120 R", tabInterval: 36, listType: "number", listBullet: "•", listFormat: "^#.", listNumbers: "i", listStart: 3,
    listAlign: "right", listAfter: "en", listTab: null,
  };
  const style = engineStyleOf(controls, [{ id: "x" }]);
  assert.equal(style.font, "fonts/NotoSerifJP-wght.ttf");
  assert.equal(style.fontSize, 18);
  assert.equal(style.leading, 22);
  assert.equal(style.direction, "rtl");
  assert.equal(style.language, "ar");
  assert.deepEqual(style.features, ["onum", "-liga"]);
  assert.deepEqual(style.wordSpacing, { min: 0.8, desired: 1, max: 1.5 });
  assert.deepEqual(style.letterSpacing, { min: 0, desired: 0, max: 0.05 });
  assert.deepEqual(style.indents, { left: 10, right: 0, firstLine: -10, lastLineRight: 0 });
  // Keep options: none if not set; all lines, or at the start and end.
  assert.deepEqual([style.keepWithNext, style.keepLines], [0, null]);
  assert.equal(engineStyleOf({ ...controls, keepLines: "all", keepWithNext: 2 }).keepLines, "all");
  assert.equal(engineStyleOf({ ...controls, keepWithNext: 2.7 }).keepWithNext, 2);
  assert.deepEqual(engineStyleOf({ ...controls, keepLines: "edges", keepStart: 3, keepEnd: null }).keepLines, { start: 3, end: 2 });
  // Space before and after: none if not set (a style saved before them), never below 0.
  assert.deepEqual([style.spaceBefore, style.spaceAfter], [0, 0]);
  const spaced = engineStyleOf({ ...controls, spaceBefore: 6, spaceAfter: -3 });
  assert.deepEqual([spaced.spaceBefore, spaced.spaceAfter], [6, 0]);
  assert.equal(style.composer, "single-line");
  assert.equal(style.hyphenation.weight, 7);
  assert.equal(style.hyphenation.capitalized, false);
  // Hyphenated in the text's language, unless a dictionary is chosen.
  assert.equal("language" in style.hyphenation, false);
  assert.equal(engineStyleOf({ ...controls, hyphenLanguage: "de-1901" }).hyphenation.language, "de-1901");
  assert.deepEqual(style.tabs.map((stop) => [stop.position, stop.align]), [[36, "left"], [120, "right"]]);
  assert.deepEqual(style.list, { type: "number", bullet: "•", format: "^#.", numbers: "i", start: 3, align: "right", after: " ", tab: null });
  assert.deepEqual(style.modifiers, [{ id: "x" }]);
  // Auto leading; a size not above 0, or none, can't be set.
  assert.equal(engineStyleOf({ ...controls, autoLeading: true, leading: null }).leading, "auto");
  // Auto leading's amount: a fraction of its percent; none (120%) if not set or not above 0.
  assert.equal(engineStyleOf({ ...controls, autoLeadingPercent: 150 }).autoLeading, 1.5);
  assert.equal("autoLeading" in style, false);
  assert.equal("autoLeading" in engineStyleOf({ ...controls, autoLeadingPercent: 0 }), false);
  assert.equal(engineStyleOf({ ...controls, fontSize: 0 }), null);
  assert.equal(engineStyleOf({ ...controls, wordSpaceDesired: null }), null);
  assert.equal(engineStyleOf({ ...controls, tolerance: -1 }), null);
});
