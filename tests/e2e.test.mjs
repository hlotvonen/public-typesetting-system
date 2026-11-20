// End-to-end tests with the real shaper (harfbuzzjs) and EB Garamond: every
// modifier and the combinations that once went wrong, on both composers.
// Each case checks that no line leaves its span and no glyphs overlap, and
// compares the lines' positions with tests/snapshots/e2e.json.
//
// Run with: npm test. After an intended change: npm run test:update, and
// review the snapshot diff.

import { test, after } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import * as hb from "harfbuzzjs";
import bidiFactory from "bidi-js";
import { compose, createFrame, ellipse, rectangle } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { render } from "../src/render.js";
import { createHyphenator } from "../src/hyphenator.js";
import modifierList from "../modifiers/index.js";
import { ARABIC_WITH_NUMBERS, SAMPLES } from "../demo/samples.js";
import { bidiOf } from "../src/bidi.js";
import * as linebreak from "@cto.af/linebreak";
import { lineBreaksOf } from "../src/linebreak.js";

const { loadFont, shape } = shaperOf(hb);
const bidi = bidiOf(bidiFactory());

const root = new URL("../", import.meta.url);
const read = (path) => fs.readFileSync(new URL(path, root));
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));
const garamond = loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond");
const noto = loadFont(read("fonts/NotoSerif-wdth-wght.ttf"), "Noto Serif");
const naskh = loadFont(read("fonts/NotoNaskhArabic-wght.ttf"), "Noto Naskh Arabic");
const naskhTatweel = shape({ text: "\u0640", style: { font: naskh, fontSize: 12 } })[0].gid;
const hyphenate = createHyphenator(read("hyphenation/hyph-en-us.pat.txt").toString(), read("hyphenation/hyph-en-us.hyp.txt").toString());

const SNAPSHOTS = new URL("snapshots/e2e.json", import.meta.url);
const update = Boolean(process.env.UPDATE_SNAPSHOTS);
const stored = fs.existsSync(SNAPSHOTS) ? JSON.parse(fs.readFileSync(SNAPSHOTS)) : {};
const written = {};

const TEXT = "Call me Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse, and nothing particular to interest me on shore, I thought I would sail about a little and see the watery part of the world.\nIt is a way I have of driving off the spleen. Whenever I find myself growing grim about the mouth.\nThis is my substitute for pistol and ball.";
const M = (id, params = {}) => ({ id, enabled: true, params });

const cases = {
  "none": [[]],
  "justify": [[M("justify")]],
  "justify + center": [[M("justify"), M("align-center")]],
  "semi": [[M("semi-justify")], { wordSpacing: { min: 0.8, desired: 1, max: 1.5 } }],
  "center": [[M("align-center")]],
  "alternate left-right rag": [[M("alternate-left-right-rag")]],
  "semi + alternate left-right rag": [[M("semi-justify"), M("alternate-left-right-rag")], { wordSpacing: { min: 0.8, desired: 1, max: 1.5 } }],
  "center on a word space": [[M("center-on-word-space")]],
  "center on a word space at 20%": [[M("center-on-word-space", { position: 20 })]],
  "semi + center on a word space": [[M("semi-justify"), M("center-on-word-space")], { wordSpacing: { min: 0.8, desired: 1, max: 4 } }],
  "center on a word space + semi": [[M("center-on-word-space"), M("semi-justify")], { wordSpacing: { min: 0.8, desired: 1, max: 4 } }],
  "stretch sentence spaces": [[M("stretch-sentence-spaces")]],
  "stretch sentence spaces, fallback": [[M("stretch-sentence-spaces", { fallback: "justify" })]],
  "alternate justified rag": [[M("alternate-justified-rag")]],
  "relative indent + alternate justified rag": [[M("relative-indent"), M("alternate-justified-rag")]],
  "relative indent + center": [[M("relative-indent"), M("align-center")]],
  "center on a letter": [[M("center-on-letter")]],
  "semi + center on a letter": [[M("semi-justify"), M("center-on-letter")], { wordSpacing: { min: 0.8, desired: 1, max: 4 } }],
  "mesostic": [[M("mesostic")]],
  "semi + mesostic": [[M("semi-justify"), M("mesostic")], { wordSpacing: { min: 0.8, desired: 1, max: 3 } }],
  "tex justify": [[M("tex-justify")], { wordSpacing: { min: 2 / 3, desired: 1, max: 1.5 } }],
  "bind short words": [[M("justify"), M("bind-short-words")]],
  "avoid runts, 3 words": [[M("justify"), M("avoid-runts", { minWords: 3 })]],
  "run-in": [[M("justify"), M("run-in-paragraphs")], {}, "Call me Ishmael. Some years ago, never mind how long precisely, having little.\nNo money.\nNothing on shore.\nI thought I would sail about a little and see the watery part of the world."],
  "hyphenation + justify": [[M("justify")], { hyphenation: { enabled: true } }],
  "letter spacing + scaling": [[M("justify")], { letterSpacing: { min: -0.05, desired: 0, max: 0.1 }, glyphScaling: { min: 0.97, desired: 1, max: 1.03 } }],
  "width axis": [[M("semi-justify")], { font: noto, widthAxis: { enabled: true, min: 75, desired: 90, max: 100 } }],
  "narrow overflow": [[M("semi-justify")], { width: 60 }],
  "empty paragraphs": [[M("justify"), M("align-center")], {}, "\nA b\n"],
  "wrap around an ellipse": [[M("justify")], { hyphenation: { enabled: true }, frame: { wraps: [{ points: ellipse(124, 110, 45, 55), offset: 6 }] } }],
  "wrap, largest side, center on a word space": [[M("center-on-word-space")], { frame: { side: "largest", wraps: [{ points: rectangle(40, 60, 70, 60), offset: 4 }] } }],
  "max chars": [[M("max-chars", { maxChars: 30 })]],
  "cascade + justify": [[M("cascading-word-sizes"), M("justify")]],
  "size justify": [[M("size-justify", { maxSize: 40 })]],
  "anchored objects + justify": [[M("justify")], { objects: { width: 36, height: 24 } }, "\uFFFC Call me Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse, and nothing \uFFFC particular to interest me on shore.\nIt is a way I have of driving off the spleen.\uFFFC"],
  "anchored objects + center on a word space, auto leading": [[M("center-on-word-space")], { leading: "auto", objects: { width: 20, height: 30 } }, "Call me \uFFFC Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse."],
};

for (const composer of ["single-line", "paragraph"]) {
  for (const [name, [modifiers, options = {}, text = TEXT]] of Object.entries(cases)) {
    const key = `${composer}: ${name}`;
    test(key, () => {
      const { width = 200, frame: frameOptions, objects: size, ...style } = options;
      const paragraphStyle = { font: garamond, fontSize: 12, leading: 15, composer, modifiers, ...style };
      const objectsIn = (t) => (size ? [...t.matchAll(/\uFFFC/g)].map((m) => ({ char: m.index, ...size })) : []);
      const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style: paragraphStyle, objects: objectsIn(t) })) };
      const { lines } = compose(story, createFrame(24, 24, width, 400, frameOptions), { checkFast: true, shape, hyphenate, bidi, modifiers: registry });
      checkLines(key, lines);
      const snapshot = lines.map(describe);
      written[key] = snapshot;
      if (!update && stored[key]) assert.deepEqual(snapshot, stored[key], `${key}: lines differ from the snapshot`);
    });
  }
}

// Arabic (samples.js), right to left in Noto Naskh Arabic: the stacks whose
// meaning doesn't depend on Latin text, with wraps, indents and the
// settings Arabic turns off (letter spacing, hyphenation).
const arabicCases = {
  "none": [[]],
  "justify": [[M("justify")]],
  "justify + center": [[M("justify"), M("align-center")]],
  "semi": [[M("semi-justify")], { wordSpacing: { min: 0.8, desired: 1, max: 1.5 } }],
  "alternate left-right rag": [[M("alternate-left-right-rag")]],
  "soft justify": [[M("soft-justify")]],
  "rag pattern": [[M("rag-pattern")]],
  "rag no word on air": [[M("rag-no-word-on-air")]],
  "center on a word space": [[M("center-on-word-space")]],
  "relative indent + alternate justified rag": [[M("relative-indent"), M("alternate-justified-rag")]],
  "short last line to end + center": [[M("short-last-line-to-end"), M("align-center")]],
  "run-in + justify": [[M("justify"), M("run-in-paragraphs")]],
  "indents + justify": [[M("justify")], { indents: { left: 10, right: 30, firstLine: 15 } }],
  "wrap around an ellipse": [[M("justify")], { frame: { wraps: [{ points: ellipse(124, 110, 45, 55), offset: 6 }] } }],
  "wrap, right side": [[M("justify")], { frame: { side: "right", wraps: [{ points: rectangle(60, 60, 70, 60), offset: 4 }] } }],
  "justify + kashida": [[M("justify")], { kashida: { enabled: true, max: 1 } }],
  "semi + kashida": [[M("semi-justify")], { kashida: { enabled: true, max: 0.5 }, wordSpacing: { min: 0.8, desired: 1, max: 1.5 } }],
  "soft justify + kashida": [[M("soft-justify")], { kashida: { enabled: true, max: 1 } }],
  "letter spacing + scaling, hyphenation on": [[M("justify")], {
    letterSpacing: { min: -0.05, desired: 0, max: 0.1 }, glyphScaling: { min: 0.97, desired: 1, max: 1.03 }, hyphenation: { enabled: true },
  }],
};

for (const composer of ["single-line", "paragraph"]) {
  for (const [name, [modifiers, options = {}]] of Object.entries(arabicCases)) {
    const key = `arabic, ${composer}: ${name}`;
    test(key, () => {
      const { width = 200, frame: frameOptions, ...style } = options;
      const paragraphStyle = { font: naskh, fontSize: 12, leading: 18, direction: "rtl", language: "ar", composer, modifiers, ...style };
      const story = { paragraphs: SAMPLES.arabic.text.split("\n").map((t) => ({ text: t, style: paragraphStyle })) };
      const { lines } = compose(story, createFrame(24, 24, width, 600, frameOptions), { checkFast: true, shape, hyphenate, bidi, modifiers: registry });
      assert.ok(lines.every((line) => line.direction === "rtl" && line.break !== "hyphen"));
      assert.ok(lines.every((line) => line.expansions.every((e) => e.kind !== "letter")));
      // Kashidas are Noto Naskh's tatweel, each in its gap.
      const kashidas = lines.flatMap((line) => line.items.filter((item) => item.kashida));
      assert.equal(kashidas.length > 0, Boolean(style.kashida?.enabled), `${key}: kashidas`);
      for (const item of kashidas) assert.equal(item.gid, naskhTatweel);
      checkLines(key, lines);
      const snapshot = lines.map(describe);
      written[key] = snapshot;
      if (!update && stored[key]) assert.deepEqual(snapshot, stored[key], `${key}: lines differ from the snapshot`);
    });
  }
}

// Mixed directions (bidi), with real fonts: Arabic with numbers and
// brackets, right to left in Noto Naskh; English quoting Arabic, each
// paragraph in its own direction, in EB Garamond with Noto Naskh for what it
// lacks.
const MIXED_TEXT = SAMPLES.mixed.text;
const bidiCases = {
  "arabic with numbers": [[], { font: naskh, direction: "rtl", text: ARABIC_WITH_NUMBERS }],
  "arabic with numbers + justify": [[M("justify")], { font: naskh, direction: "rtl", text: ARABIC_WITH_NUMBERS, width: 150 }],
  "mixed, fallback": [[], { font: garamond, fallbackFonts: [naskh], direction: "auto", text: MIXED_TEXT }],
  "mixed, fallback + justify": [[M("justify")], { font: garamond, fallbackFonts: [naskh], direction: "auto", text: MIXED_TEXT }],
};

for (const composer of ["single-line", "paragraph"]) {
  for (const [name, [modifiers, { text, width = 200, ...style }]] of Object.entries(bidiCases)) {
    const key = `bidi, ${composer}: ${name}`;
    test(key, () => {
      const paragraphStyle = { fontSize: 12, leading: 18, composer, modifiers, ...style };
      const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style: paragraphStyle })) };
      const { lines } = compose(story, createFrame(24, 24, width, 600), { checkFast: true, shape, hyphenate, bidi, modifiers: registry });
      checkLines(key, lines);
      // Numbers read left to right, wherever they are.
      for (const line of lines) {
        const { text: t } = story.paragraphs[line.paragraph];
        for (const match of t.matchAll(/\d+/g)) {
          const xs = line.items.filter((item) => item.char >= match.index && item.char < match.index + match[0].length).map((item) => item.x);
          assert.deepEqual(xs, [...xs].sort((a, b) => a - b), `${key}: ${match[0]} left to right`);
        }
      }
      const snapshot = lines.map(describe);
      written[key] = snapshot;
      if (!update && stored[key]) assert.deepEqual(snapshot, stored[key], `${key}: lines differ from the snapshot`);
    });
  }
}

test("mixed: the paragraphs' directions, Arabic in the fallback font, the English kept in EB Garamond", () => {
  const style = { font: garamond, fallbackFonts: [naskh], fontSize: 12, leading: 18, direction: "auto" };
  const story = { paragraphs: MIXED_TEXT.split("\n").map((t) => ({ text: t, style })) };
  const { lines } = compose(story, createFrame(24, 24, 200, 600), { checkFast: true, shape, hyphenate, bidi, modifiers: registry });
  const directions = story.paragraphs.map((_, p) => lines.find((line) => line.paragraph === p).direction);
  assert.deepEqual(directions, ["ltr", "rtl"]);
  const items = lines.filter((line) => line.paragraph === 0).flatMap((line) => line.items);
  const fontOf = (pattern) => new Set(items.filter((item) => pattern.test(MIXED_TEXT[item.char] ?? "")).map((item) => item.font.name));
  assert.deepEqual([...fontOf(/\p{Script=Arabic}/u)], ["Noto Naskh Arabic"]);
  assert.deepEqual([...fontOf(/[A-Za-z]/)], ["EB Garamond"]);
  assert.ok(lines.some((line) => line.meta.reordered));
});

// Line breaks by UAX #14 (options.lineBreaks), as the demo sets them: each
// sample in its font, justified, the English hyphenated too, and Korean with
// its modifiers.
const lineBreaks = lineBreaksOf(linebreak);
const notoKR = loadFont(read(SAMPLES.korean.font), "Noto Serif KR");
const notoThai = loadFont(read(SAMPLES.thai.font), "Noto Serif Thai");
const notoJP = loadFont(read(SAMPLES.japanese.font), "Noto Serif JP");
const notoSC = loadFont(read(SAMPLES.chinese.font), "Noto Serif SC");
const notoLao = loadFont(read(SAMPLES.lao.font), "Noto Serif Lao");
const notoKhmer = loadFont(read(SAMPLES.khmer.font), "Noto Serif Khmer");
const notoMyanmar = loadFont(read(SAMPLES.burmese.font), "Noto Serif Myanmar");
const notoDeva = loadFont(read(SAMPLES.hindi.font), "Noto Serif Devanagari");
const notoBeng = loadFont(read(SAMPLES.bengali.font), "Noto Serif Bengali");
const notoGuru = loadFont(read(SAMPLES.punjabi.font), "Noto Serif Gurmukhi");
const uaxCases = {
  "english, justify": [[M("justify")], { font: garamond, text: SAMPLES.english.text }],
  "english, hyphenation + justify": [[M("justify")], { font: garamond, hyphenation: { enabled: true }, text: SAMPLES.english.text }],
  "verse": [[M("align-center")], { font: garamond, text: SAMPLES.verse.text }],
  "arabic, justify + kashida": [[M("justify")], { font: naskh, direction: "rtl", language: "ar", kashida: { enabled: true, max: 1 }, text: SAMPLES.arabic.text }],
  "mixed, fallback + justify": [[M("justify")], { font: garamond, fallbackFonts: [naskh], direction: "auto", text: MIXED_TEXT }],
  "arabic with numbers + justify": [[M("justify")], { font: naskh, direction: "rtl", text: ARABIC_WITH_NUMBERS, width: 150 }],
  "korean, justify": [[M("justify")], { font: notoKR, language: "ko", text: SAMPLES.korean.text }],
  "korean, line breaks (korean) + avoid runts + justify": [[M("justify"), M("korean-breaks"), M("avoid-runts")], { font: notoKR, language: "ko", text: SAMPLES.korean.text }],
};

// Thai, Lao, Khmer, Burmese, Japanese and Chinese, which break only at
// spaces without UAX #14, so aren't compared below; and Hindi, Bengali and
// Punjabi.
const thaiCases = {
  "thai": [[], { font: notoThai, language: "th", text: SAMPLES.thai.text }],
  "thai, justify": [[M("justify")], { font: notoThai, language: "th", text: SAMPLES.thai.text }],
  "thai, word gaps distributed + justify": [[M("thai-word-gaps", { distribute: true }), M("justify")], { font: notoThai, language: "th", text: SAMPLES.thai.text }],
  "thai, semi": [[M("semi-justify")], { font: notoThai, language: "th", text: SAMPLES.thai.text, wordSpacing: { min: 0.8, desired: 1, max: 1.5 } }],
  "japanese": [[], { font: notoJP, language: "ja", text: SAMPLES.japanese.text }],
  "japanese, justify": [[M("justify")], { font: notoJP, language: "ja", text: SAMPLES.japanese.text }],
  "japanese, japanese normal + justify": [[M("justify"), M("japanese", { strictness: "normal" })], { font: notoJP, language: "ja", text: SAMPLES.japanese.text }],
  "japanese, japanese loose + justify": [[M("justify"), M("japanese", { strictness: "loose" })], { font: notoJP, language: "ja", text: SAMPLES.japanese.text, width: 120 }],
  "japanese, japanese hang + half em on first lines + jis + justify": [
    [M("justify"), M("japanese", { hang: true, lineHead: "first-half", lineEnd: "jis" })], { font: notoJP, language: "ja", text: SAMPLES.japanese.text },
  ],
  "chinese, justify": [[M("justify")], { font: notoSC, language: "zh-Hans", text: SAMPLES.chinese.text }],
  "lao, justify": [[M("justify")], { font: notoLao, language: "lo", text: SAMPLES.lao.text }],
  "khmer, justify": [[M("justify")], { font: notoKhmer, language: "km", text: SAMPLES.khmer.text }],
  "burmese, justify": [[M("justify")], { font: notoMyanmar, language: "my", text: SAMPLES.burmese.text }],
  "hindi, justify": [[M("justify")], { font: notoDeva, language: "hi", text: SAMPLES.hindi.text }],
  "hindi, headline + justify": [[M("headline"), M("justify")], { font: notoDeva, language: "hi", text: SAMPLES.hindi.text }],
  "hindi, justify + headline after word spaces": [[M("justify"), M("headline", { order: "after", max: 0.1 })], { font: notoDeva, language: "hi", text: SAMPLES.hindi.text }],
  "bengali, headline + justify": [[M("headline"), M("justify")], { font: notoBeng, language: "bn", text: SAMPLES.bengali.text }],
  "punjabi, headline + justify": [[M("headline"), M("justify")], { font: notoGuru, language: "pa", text: SAMPLES.punjabi.text }],
};

for (const composer of ["single-line", "paragraph"]) {
  for (const [name, [modifiers, { text, width = 200, ...style }]] of Object.entries({ ...uaxCases, ...thaiCases })) {
    const key = `uax14, ${composer}: ${name}`;
    test(key, () => {
      const paragraphStyle = { fontSize: 12, leading: 18, composer, modifiers, ...style };
      const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style: paragraphStyle })) };
      const { lines } = compose(story, createFrame(24, 24, width, 2000), { checkFast: true, shape, hyphenate, bidi, lineBreaks, modifiers: registry });
      checkLines(key, lines);
      const snapshot = lines.map(describe);
      written[key] = snapshot;
      if (!update && stored[key]) assert.deepEqual(snapshot, stored[key], `${key}: lines differ from the snapshot`);
    });
  }
}

test("a hyphenated line ends as its last letters shaped with the hyphen: no kerning across the break", () => {
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "paragraph", modifiers: [M("justify")], hyphenation: { enabled: true } };
  const paragraphs = SAMPLES.english.text.split("\n").filter(Boolean);
  let moved = 0;
  for (const width of [150, 250]) {
    const { lines } = compose({ paragraphs: paragraphs.map((text) => ({ text, style })) }, createFrame(0, 0, width, 9000),
      { checkFast: true, shape, hyphenate, modifiers: registry });
    for (const line of lines.filter((l) => l.break === "hyphen")) {
      const text = paragraphs[line.paragraph];
      const hyphen = line.items.at(-1);
      const end = line.items.at(-2).char + 1;
      let start = end;
      while (start > 0 && /\p{L}/u.test(text[start - 1])) start--;
      const alone = shape({ text: `${text.slice(start, end)}-`, style: { font: garamond, fontSize: 12 }, direction: "ltr" });
      const fragment = line.items.filter((item) => item.char >= start && item.char < end);
      const sum = (list) => list.reduce((total, item) => total + item.width, 0);
      assert.ok(Math.abs(sum(fragment) + hyphen.width - sum(alone)) < 1e-9, `${text.slice(start, end)}-`);
      if (hyphen.dx) moved++;
    }
  }
  assert.ok(moved >= 2, "ac-, No- are kerned against the letter after them");
});

test("opentype patterns: EB Garamond's small caps, superscripts and fractions; all but lowercase small caps narrower", () => {
  const text = "MTV:llä kello 3:00 am elää).1 ja 1/2 kg";
  const set = (modifiers, features = []) => {
    const style = { font: garamond, fontSize: 12, leading: 15, features, modifiers };
    const [line] = compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, 1000, 100), { checkFast: true, shape, modifiers: registry }).lines;
    return new Map(line.items.map((item) => [item.char, item]));
  };
  const plain = set([]);
  const patterned = set([M("opentype-patterns", { fractions: true })]);
  for (const s of ["MTV", "am", "1 ", "1/2"]) {
    const at = s === "1 " ? text.indexOf(").1") + 2 : text.indexOf(s);
    const range = [...Array(s.trim().length).keys()].map((k) => at + k);
    assert.ok(range.some((k) => plain.get(k)?.gid !== patterned.get(k)?.gid), s);
    const width = (items) => range.reduce((sum, k) => sum + (items.get(k)?.width ?? 0), 0);
    assert.ok(s === "am" ? width(patterned) > width(plain) : width(patterned) < width(plain), s);
  }
  // The rest as it was; the paragraph's features apply too.
  assert.equal(patterned.get(text.indexOf("ja")).gid, plain.get(text.indexOf("ja")).gid);
  const caps = set([], ["smcp"]);
  assert.notEqual(caps.get(text.indexOf("ja")).gid, plain.get(text.indexOf("ja")).gid);
});

test("narrow parentheses: Noto Serif's width axis narrows the aside; EB Garamond, without one, is as it was", () => {
  const text = "One (two (three) four) five [six] seven";
  const set = (font, modifiers, widthAxis) => {
    const style = { font, fontSize: 12, leading: 15, modifiers, ...(widthAxis ? { widthAxis } : {}) };
    const [line] = compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, 1000, 100), { checkFast: true, shape, modifiers: registry }).lines;
    return new Map(line.items.map((item) => [item.char, item]));
  };
  const width = (items, from, to) => [...items.values()].filter((item) => item.char >= from && item.char < to).reduce((sum, item) => sum + item.width, 0);
  const aside = [text.indexOf("("), text.indexOf(" five")];
  const plain = set(noto, []);
  const narrow = set(noto, [M("narrow-parentheses")]);
  assert.ok(width(narrow, ...aside) < width(plain, ...aside) * 0.95);
  assert.equal(narrow.get(aside[0]).variations.wdth, 80);
  for (const s of ["One", "five", "six"]) assert.equal(width(narrow, text.indexOf(s), text.indexOf(s) + s.length), width(plain, text.indexOf(s), text.indexOf(s) + s.length), s);
  // Without the marks; with brackets; past the font's range, its minimum.
  const inside = set(noto, [M("narrow-parentheses", { marks: false, brackets: true, width: 10 })]);
  assert.equal(inside.get(aside[0]).variations, null);
  assert.equal(inside.get(aside[0] + 1).variations.wdth, noto.axes.wdth.min);
  assert.equal(inside.get(text.indexOf("six")).variations.wdth, noto.axes.wdth.min);
  // The paragraph's width axis leaves the aside at its width.
  const justified = set(noto, [M("narrow-parentheses"), M("justify")], { enabled: true, min: 75, desired: 100, max: 100 });
  assert.equal(justified.get(aside[0]).widthRange, undefined);
  assert.ok(justified.get(0).widthRange);
  const garamondPlain = set(garamond, []);
  const garamondNarrow = set(garamond, [M("narrow-parentheses")]);
  assert.equal(width(garamondNarrow, ...aside), width(garamondPlain, ...aside));
});

test("hyphenation inside a ligature: each side of the break shaped on its own, in both composers", () => {
  const text = "The difficult office offered affluent coffee";
  const glyphs = (piece) => shape({ text: piece, style: { font: garamond, fontSize: 12 }, direction: "ltr" }).map((item) => item.gid);
  const broken = new Set();
  for (const composer of ["single-line", "paragraph"]) {
    for (let width = 60; width <= 130; width += 5) {
      const style = { font: garamond, fontSize: 12, leading: 15, composer, modifiers: [M("justify")], hyphenation: { enabled: true } };
      const { lines } = compose({ paragraphs: [{ text, style }] }, createFrame(0, 0, width, 900), { checkFast: true, shape, hyphenate, modifiers: registry });
      // Characters in order, none twice: a ligature's item has its first.
      const chars = lines.flatMap((line) => line.items.filter((item) => item.char >= 0).map((item) => item.char));
      assert.ok(chars.every((char, n) => n === 0 || char > chars[n - 1]), `${width}: characters in order`);
      lines.forEach((line, n) => {
        if (line.break !== "hyphen") return;
        const k = lines[n + 1].items.find((item) => item.char >= 0).char;
        let start = k;
        while (start > 0 && /\p{L}/u.test(text[start - 1])) start--;
        let end = k;
        while (end < text.length && /\p{L}/u.test(text[end])) end++;
        const before = line.items.filter((item) => item.char >= start || item.char < 0).map((item) => item.gid);
        const after = lines[n + 1].items.filter((item) => item.char >= k && item.char < end).map((item) => item.gid);
        assert.deepEqual(before, glyphs(`${text.slice(start, k)}-`), `${text.slice(start, k)}-`);
        assert.deepEqual(after, glyphs(text.slice(k, end)), text.slice(k, end));
        broken.add(`${text.slice(start, k)}-${text.slice(k, end)}`);
      });
    }
  }
  // Each of these breaks inside EB Garamond's ff or ffi.
  for (const word of ["of-fice", "cof-fee", "of-fered"]) assert.ok(broken.has(word), `${word} in ${[...broken]}`);
});

test("thai: Noto Serif Thai has every glyph; justified lines widen the gaps between words, and every one is set", () => {
  const style = { font: notoThai, fontSize: 12, leading: 18, language: "th", composer: "paragraph", modifiers: [M("justify")] };
  const story = { paragraphs: SAMPLES.thai.text.split("\n").map((t) => ({ text: t, style })) };
  const { lines } = compose(story, createFrame(24, 24, 200, 2000), { checkFast: true, shape, lineBreaks, modifiers: registry });
  assert.ok(lines.every((line) => line.items.every((item) => item.gid !== 0)), "no missing glyphs");
  assert.ok(lines.filter((line) => line.break === "char").length > lines.length / 2, "most lines end between words");
  assert.ok(lines.some((line) => line.meta.wordGap > 0));
  assert.ok(lines.every((line) => !line.meta.dropped));
});

test("japanese: Noto Serif JP has every glyph; justified lines keep kinsoku, and every one is set", () => {
  const style = { font: notoJP, fontSize: 12, leading: 18, language: "ja", composer: "paragraph", modifiers: [M("justify")] };
  const text = SAMPLES.japanese.text;
  const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style })) };
  const { lines } = compose(story, createFrame(24, 24, 200, 2000), { checkFast: true, shape, lineBreaks, modifiers: registry });
  assert.ok(lines.every((line) => line.items.every((item) => item.gid !== 0)), "no missing glyphs");
  const paragraphs = text.split("\n");
  for (const line of lines) {
    const first = paragraphs[line.paragraph][line.items[0].char];
    const last = paragraphs[line.paragraph][line.items.at(-1).char];
    assert.ok(!"、。」）ーぁぃぅぇぉっゃゅょァィゥェォッャュョ".includes(first), `a line starts with ${first}`);
    assert.ok(!"「（".includes(last), `a line ends with ${last}`);
  }
  // Kanji and kana each an em, never kerned (Noto Serif JP kerns あ。).
  for (const line of lines) {
    for (const item of line.items) {
      const char = paragraphs[line.paragraph][item.char];
      if (/[\p{sc=Hani}\p{sc=Hira}\p{sc=Kana}]/u.test(char) && !/[ーぁぃぅぇぉっゃゅょァィゥェォッャュョ]/u.test(char)) assert.equal(item.width, 12, char);
    }
  }
  assert.ok(lines.some((line) => line.meta.mixedSpace > 0), "Japanese–Western spacing");
  assert.ok(lines.some((line) => line.meta.cjkGap > 0), "gaps between kanji and kana");
  assert.ok(lines.some((line) => line.meta.aki > 0), "punctuation's aki tightened");
  assert.ok(lines.some((line) => line.meta.lineEnd === "drop"), "a comma or full stop at a line's end set solid");
  assert.ok(lines.every((line) => !line.meta.dropped));
  // Every justified line's last item ends at the span's end: punctuation
  // keeping its aki there has it inside its advance.
  for (const line of lines.filter((l, k) => lines[k + 1]?.paragraph === l.paragraph)) {
    const last = line.items.filter((item) => !item.isSpace).at(-1);
    const gap = line.span.x1 - (last.x + last.width);
    assert.ok(Math.abs(gap) < 0.01, `line ${line.start} ends ${gap} short`);
  }
});

test("new samples: each font has every glyph of its sample, and Lao, Khmer and Burmese break between words", () => {
  for (const [name, font] of [["chinese", notoSC], ["lao", notoLao], ["khmer", notoKhmer], ["burmese", notoMyanmar], ["hindi", notoDeva],
    ["bengali", notoBeng], ["punjabi", notoGuru]]) {
    const style = { font, fontSize: 12, leading: 18, language: SAMPLES[name].language, composer: "paragraph", modifiers: [M("justify")] };
    const story = { paragraphs: SAMPLES[name].text.split("\n").map((t) => ({ text: t, style })) };
    const { lines } = compose(story, createFrame(24, 24, 200, 4000), { checkFast: true, shape, lineBreaks, modifiers: registry });
    assert.ok(lines.every((line) => line.items.every((item) => item.gid !== 0)), `${name}: no missing glyphs`);
    assert.ok(lines.every((line) => !line.meta.dropped), `${name}: every line set`);
    if (["lao", "khmer", "burmese"].includes(name)) assert.ok(lines.some((line) => line.break === "char" && line.meta.wordGap > 0), `${name}: gaps between words`);
  }
});

test("hindi: no letter spacing under the headline, and Headline draws it across every gap it stretches", () => {
  const style = {
    font: notoDeva, fontSize: 12, leading: 18, language: "hi", composer: "paragraph", modifiers: [M("headline"), M("justify")],
    letterSpacing: { min: 0, desired: 0, max: 0.2 },
  };
  const text = SAMPLES.hindi.text;
  const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style })) };
  const { lines } = compose(story, createFrame(24, 24, 200, 2000), { checkFast: true, shape, lineBreaks, modifiers: registry });
  const band = notoDeva.headline("Deva");
  assert.deepEqual(band, { bottom: 555, top: 622 });
  let bars = 0;
  for (const line of lines) {
    const deva = (item) => item?.kind === "glyph" && /\p{sc=Deva}/u.test(text.split("\n")[line.paragraph][item.char] ?? "");
    for (const e of line.expansions) {
      if (e.kind === "letter") assert.ok(!(deva(line.items[e.after]) && deva(line.items[e.after + 1])), "letter spacing between two Devanagari letters");
    }
    line.items.forEach((item, k) => {
      if (item.kind !== "rule") return;
      bars++;
      const [before, next] = [line.items[k - 1], line.items[k + 1]];
      assert.ok(Math.abs(before.x + before.width - item.x) < 0.01 && Math.abs(item.x + item.width - next.x) < 0.01, "a bar fills its gap");
      assert.ok(Math.abs(item.top - 622 * 0.012) < 1e-9 && Math.abs(item.bottom - 555 * 0.012) < 1e-9);
    });
  }
  assert.ok(bars > 0 && lines.some((line) => line.meta.headline > 0));
  // Without the modifier, nothing stretches it.
  const plain = compose({ paragraphs: story.paragraphs.map((p) => ({ ...p, style: { ...style, modifiers: [M("justify")] } })) },
    createFrame(24, 24, 200, 2000), { shape, lineBreaks, modifiers: registry }).lines;
  assert.ok(plain.every((line) => !line.items.some((item) => item.kind === "rule") && !(line.meta.headline > 0)));
});

test("bengali and punjabi: their fonts' headlines are found, and Headline draws them across every gap it stretches", () => {
  for (const [name, font, script, band] of [["bengali", notoBeng, "Beng", { bottom: 570, top: 621 }], ["punjabi", notoGuru, "Guru", { bottom: 555, top: 621 }]]) {
    assert.deepEqual(font.headline(script), band, name);
    const style = { font, fontSize: 12, leading: 18, language: SAMPLES[name].language, composer: "paragraph", modifiers: [M("headline"), M("justify")] };
    const story = { paragraphs: SAMPLES[name].text.split("\n").map((t) => ({ text: t, style })) };
    const { lines } = compose(story, createFrame(24, 24, 200, 2000), { checkFast: true, shape, lineBreaks, modifiers: registry });
    let bars = 0;
    for (const line of lines) {
      line.items.forEach((item, k) => {
        if (item.kind !== "rule") return;
        bars++;
        const [before, next] = [line.items[k - 1], line.items[k + 1]];
        assert.ok(Math.abs(before.x + before.width - item.x) < 0.01 && Math.abs(item.x + item.width - next.x) < 0.01, `${name}: a bar fills its gap`);
        assert.ok(Math.abs(item.top - band.top * 0.012) < 1e-9 && Math.abs(item.bottom - band.bottom * 0.012) < 1e-9, `${name}: at the headline`);
      });
    }
    assert.ok(bars > 50, `${name}: ${bars} bars`);
  }
});

test("hindi: a word too long for its line breaks between syllables, never inside a conjunct", () => {
  const style = { font: notoDeva, fontSize: 12, leading: 18, language: "hi", composer: "paragraph" };
  const text = "स्वतन्त्रता प्राप्त क्षत्रिय";
  const { lines } = compose({ paragraphs: [{ text, style }] }, createFrame(24, 24, 14, 2000), { shape, lineBreaks, modifiers: registry });
  const starts = lines.map((line) => line.items[0].char);
  assert.ok(starts.some((char) => char > 0 && /\S/u.test(text[char - 1])), "a word is broken");
  for (const char of starts) {
    assert.ok(text[char - 1] !== "\u094D" && !/\p{M}/u.test(text[char]), `a line starts at ${text.slice(char)}`);
  }
});

// Where UAX #14 breaks as the engine's own rules do, the lines are the same.
// It differs on the samples only where uaxDiffers says, by how many lines:
// the engine's own rules break "(د-3)" after its hyphen, leaving "3)" to
// start a line; UAX #14 keeps a hyphen with the number after it (LB25).
const uaxDiffers = { "single-line: mixed, fallback + justify": 2, "paragraph: mixed, fallback + justify": 2 };
test("uax14: the samples set as without it, but where it breaks elsewhere", () => {
  const differ = {};
  for (const composer of ["single-line", "paragraph"]) {
    for (const [name, [modifiers, { text, width = 200, ...style }]] of Object.entries(uaxCases)) {
      const story = { paragraphs: text.split("\n").map((t) => ({ text: t, style: { fontSize: 12, leading: 18, composer, modifiers, ...style } })) };
      const frame = createFrame(24, 24, width, 2000);
      const ends = (options) => compose(story, frame, { shape, hyphenate, bidi, modifiers: registry, ...options }).lines.map((line) => `${line.paragraph}:${line.end}`);
      const own = ends({});
      const uax = ends({ lineBreaks });
      const changed = uax.filter((end) => !own.includes(end)).length;
      if (changed > 0) differ[`${composer}: ${name}`] = changed;
    }
  }
  assert.deepEqual(differ, uaxDiffers);
});

// No line leaves its span and no glyphs overlap. A right-to-left line is
// checked mirrored around its span, where it runs from x0 like any other; a
// line bidi reordered, by its items left to right as set.
function checkLines(key, lines) {
  for (const line of lines) {
    if (line.meta.reordered) {
      checkReordered(key, line);
      continue;
    }
    const rtl = line.direction === "rtl";
    const width = (item) => item.drawnWidth ?? item.width;
    const start = (item) => (rtl ? line.span.x0 + line.span.x1 - item.x - width(item) : item.x);
    const right = (item) => start(item) + width(item);
    const visible = line.items.filter((item) => !item.isSpace);
    if (visible.length === 0 || line.meta.overflow) continue;
    assert.ok(start(line.items[0]) >= line.span.x0 - 0.01, `${key}: line ${line.start} starts before its span`);
    assert.ok(right(visible.at(-1)) <= line.span.x1 + 0.01, `${key}: line ${line.start} ends after its span`);
    // Negative letter spacing may tighten letters up to its shrink, and
    // punctuation's aki (Japanese) up to its own, its ink inside its advance.
    const tightening = new Map();
    for (const e of line.expansions) {
      if (e.kind === "letter" || e.kind === "aki") tightening.set(e.after, (tightening.get(e.after) ?? 0) + Math.max(e.shrink - e.natural, 0));
    }
    line.items.forEach((item, k) => {
      const before = line.items[k - 1];
      if (k === 0 || before.isSpace) return;
      const allowed = (tightening.get(k - 1) ?? 0) + 0.01;
      assert.ok(start(item) >= right(before) - allowed, `${key}: items overlap in line ${line.start}`);
    });
  }
}

function checkReordered(key, line) {
  const width = (item) => item.drawnWidth ?? item.width;
  // Left to right. Marks (no width) sit on their base, so they're left out.
  const items = line.items.filter((item) => !item.isSpace && width(item) > 0).sort((a, b) => a.x - b.x);
  if (items.length === 0 || line.meta.overflow) return;
  assert.ok(items[0].x >= line.span.x0 - 0.01, `${key}: line ${line.start} starts before its span`);
  assert.ok(Math.max(...items.map((item) => item.x + width(item))) <= line.span.x1 + 0.01, `${key}: line ${line.start} ends after its span`);
  items.forEach((item, k) => {
    if (k === 0) return;
    const before = items[k - 1];
    assert.ok(item.x >= before.x + width(before) - 0.01, `${key}: items overlap in line ${line.start}`);
  });
}

test("an item's baselineShift, set in placeLine, moves it up or down where it's drawn, and only there", () => {
  const shift = {
    id: "shift",
    placeLine(line, ctx) {
      if (ctx.lineIndex !== 0) return;
      line.items[0].baselineShift = 4;
      line.items[1].baselineShift = -2;
    },
  };
  const style = { font: garamond, fontSize: 12, leading: 15, composer: "single-line", modifiers: [M("justify")] };
  const story = { paragraphs: [{ text: "Call me Ishmael. Some years ago, never mind how long.", style }] };
  const frame = createFrame(24, 24, 200, 400);
  const plain = compose(story, frame, { checkFast: true, shape, hyphenate, bidi, modifiers: registry });
  const shifted = compose({ paragraphs: [{ ...story.paragraphs[0], style: { ...style, modifiers: [M("justify"), M("shift")] } }] },
    frame, { checkFast: true, shape, hyphenate, bidi, modifiers: { ...registry, shift } });
  assert.deepEqual(shifted.lines.map(describe), plain.lines.map(describe));
  const ys = (result) => [...render(result, story, frame).matchAll(/translate\([\d.-]+ ([\d.-]+)\)/g)].slice(0, 3).map((m) => Math.round(Number(m[1]) * 100) / 100);
  const baseline = Math.round(shifted.lines[0].baseline * 100) / 100;
  assert.deepEqual(ys(plain), [baseline, baseline, baseline]);
  assert.deepEqual(ys(shifted), [baseline - 4, baseline + 2, baseline].map((y) => Math.round(y * 100) / 100));
});

after(() => {
  if (!update) return;
  fs.mkdirSync(new URL("snapshots/", import.meta.url), { recursive: true });
  fs.writeFileSync(SNAPSHOTS, `${JSON.stringify(written, null, 1)}\n`);
});

// A line as one string: paragraph, items, how it breaks, where its ink starts
// and ends (left to right), its baseline and span, and its pins.
function describe(line) {
  const r = (value) => (Math.round(value * 100) / 100).toFixed(2);
  const visible = line.items.filter((item) => !item.isSpace);
  const right = (item) => item.x + (item.drawnWidth ?? item.width);
  // From left to right: a right-to-left line's last letter is at its left,
  // and a reordered line's ends are wherever its letters went.
  const ink = !visible.length ? "empty"
    : line.meta.reordered ? `${r(Math.min(...visible.map((item) => item.x)))}–${r(Math.max(...visible.map(right)))}`
    : line.direction === "rtl" ? `${r(visible.at(-1).x)}–${r(right(line.items[0]))}`
    : `${r(line.items[0].x)}–${r(right(visible.at(-1)))}`;
  const pins = line.pins.map((pin) => `${pin.at}@${r(pin.x)}`).join(" ");
  return `${line.paragraph} ${line.start}-${line.end} ${line.break} ink ${ink} y ${r(line.baseline)} span ${r(line.span.x0)}–${r(line.span.x1)}${pins ? ` pins ${pins}` : ""}`;
}

test("tabs: a table of contents, page numbers at a right stop with a dot leader, in EB Garamond", () => {
  const text = ["1\tLoomings\t1", "2\tThe Carpet-Bag\t7", "10\tA Bosom Friend\t63", "100\tLeg and Arm\t521"].join("\n");
  const tabs = [{ position: 24 }, { position: 300, align: "right", leader: "." }];
  for (const composer of ["single-line", "paragraph"]) {
    const style = { font: garamond, fontSize: 12, leading: 16, tabs, composer, modifiers: [M("justify")] };
    const frame = createFrame(20, 20, 300, 200);
    const { lines } = compose({ paragraphs: text.split("\n").map((t) => ({ text: t, style })) }, frame, { shape, modifiers: registry });
    assert.equal(lines.length, 4);
    for (const line of lines) {
      const own = line.items.filter((item) => !item.leader && !item.isSpace && item.char >= 0);
      const last = own[own.length - 1];
      assert.ok(Math.abs(last.x + last.width - 320) < 1e-6, `${composer}: the page number ends at the stop`);
      const titleStart = own.find((item) => item.char === line.items.find((i) => i.kind === "tab").char + 1);
      assert.ok(Math.abs(titleStart.x - 44) < 1e-6, `${composer}: the title at the left stop`);
      const dots = line.items.filter((item) => item.leader);
      assert.ok(dots.length > 10, `${composer}: a leader`);
      const tab = line.items.filter((item) => item.kind === "tab")[1];
      for (const dot of dots) assert.ok(dot.x >= tab.x - 1e-6 && dot.x + dot.width <= tab.x + tab.width + 1e-6);
    }
    // The leaders line up: each starts on the grid of the dot's width from the frame's edge.
    const unit = lines[0].items.find((item) => item.leader).width;
    for (const line of lines) {
      const first = line.items.find((item) => item.leader);
      const steps = (first.x - 20) / unit;
      assert.ok(Math.abs(steps - Math.round(steps)) < 1e-6);
    }
  }
});
