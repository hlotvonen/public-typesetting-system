// The demo's named paragraph styles (demo/paragraph-styles.js).

import { test } from "node:test";
import assert from "node:assert/strict";
import { engineStyleOf, followParagraphs, newParagraphStyle, paragraphsIn } from "../demo/paragraph-styles.js";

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

test("a new paragraph style has an id and name not taken, and its own copy of the settings", () => {
  const stack = [{ id: "semi-justify", enabled: true, params: { a: 1 } }];
  const styles = [{ id: "ps0", name: "Basic Paragraph" }, { id: "ps1", name: "Paragraph Style 1" }];
  const style = newParagraphStyle(styles, { fontSize: 12 }, stack);
  assert.equal(style.id, "ps2");
  assert.equal(style.name, "Paragraph Style 2");
  style.stack[0].params.a = 2;
  assert.equal(stack[0].params.a, 1);
  assert.equal(newParagraphStyle(styles, {}, [], "Heading").name, "Heading");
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
  // Space before and after: none if not set (a style saved before them), never below 0.
  assert.deepEqual([style.spaceBefore, style.spaceAfter], [0, 0]);
  const spaced = engineStyleOf({ ...controls, spaceBefore: 6, spaceAfter: -3 });
  assert.deepEqual([spaced.spaceBefore, spaced.spaceAfter], [6, 0]);
  assert.equal(style.composer, "single-line");
  assert.equal(style.hyphenation.weight, 7);
  assert.equal(style.hyphenation.capitalized, false);
  assert.deepEqual(style.tabs.map((stop) => [stop.position, stop.align]), [[36, "left"], [120, "right"]]);
  assert.deepEqual(style.list, { type: "number", bullet: "•", format: "^#.", numbers: "i", start: 3, align: "right", after: " ", tab: null });
  assert.deepEqual(style.modifiers, [{ id: "x" }]);
  // Auto leading; a size not above 0, or none, can't be set.
  assert.equal(engineStyleOf({ ...controls, autoLeading: true, leading: null }).leading, "auto");
  assert.equal(engineStyleOf({ ...controls, fontSize: 0 }), null);
  assert.equal(engineStyleOf({ ...controls, wordSpaceDesired: null }), null);
  assert.equal(engineStyleOf({ ...controls, tolerance: -1 }), null);
});
