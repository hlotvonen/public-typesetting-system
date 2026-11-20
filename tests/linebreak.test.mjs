// Line breaks by UAX #14 (linebreak.js, options.lineBreaks): the breaks it
// gives, and the engine's lines with them, with a stand-in shaper: each
// grapheme one item 10 wide, spaces 5.

import { test } from "node:test";
import assert from "node:assert/strict";
import * as linebreak from "@cto.af/linebreak";
import { lineBreaksOf } from "../src/linebreak.js";
import { compose, createFrame } from "../src/engine.js";
import justify from "../modifiers/justify.js";
import japaneseModifier from "../modifiers/japanese.js";
import thaiWordGaps from "../modifiers/thai-word-gaps.js";
import centerOnLetter from "../modifiers/center-on-letter.js";

const lineBreaks = lineBreaksOf(linebreak);
const LINE_SEPARATOR = String.fromCharCode(0x2028);
const SOFT_HYPHEN = String.fromCharCode(0x00ad);

// The text with "|" at each break, "·" at each inside one, "‖" at each
// required one.
function marked(text, options) {
  let out = "";
  let last = 0;
  for (const { at, required, inside } of lineBreaks.breaks(text, options)) {
    out += text.slice(last, at) + (required ? "‖" : inside ? "·" : "|");
    last = at;
  }
  return out + text.slice(last);
}

test("English: after spaces, slashes and hyphens, around em dashes; not inside numbers", () => {
  assert.equal(marked("and/or well-known 1,000 a—b -5"), "and/|or |well-|known |1,000 |a|—|b |-5");
});

test("a soft hyphen and a zero width space are breaks; a line separator is a required one", () => {
  assert.equal(marked(`ab${SOFT_HYPHEN}cd ab​cd ab${LINE_SEPARATOR}cd`), `ab${SOFT_HYPHEN}|cd |ab​|cd |ab${LINE_SEPARATOR}‖cd`);
});

test("Japanese: between characters, not before closing brackets and full stops; small kana by strictness", () => {
  const text = "日本の「文章」です。カーボンァ";
  assert.equal(marked(text), "日|本|の|「文|章」|で|す。|カー|ボ|ンァ");
  assert.equal(marked(text, { strictness: "normal" }), "日|本|の|「文|章」|で|す。|カ|ー|ボ|ン|ァ");
});

test("Japanese, loose: also before iteration marks, CJK hyphens, centred punctuation after an ideograph, wide suffixes; inside ……", () => {
  const text = "人々東京・大阪：一〜二……百％猫！「々」A・B 5% ￥千";
  assert.equal(marked(text, { strictness: "normal" }), "人々|東|京・|大|阪：|一〜|二……|百％|猫！|「々」|A・|B |5% |￥千");
  // Between the dots, not before them (二…); not after an opening bracket
  // (「々), nor between a Latin letter and the dot (A・), nor before a narrow
  // suffix (5%).
  assert.equal(marked(text, { strictness: "loose" }), "人|々|東|京|・|大|阪|：|一|〜|二…|…|百|％|猫|！|「々」|A・|B |5% |￥|千");
});

test("Thai, Lao, Khmer and Myanmar: between the segmenter's words", () => {
  assert.equal(marked("ภาษาไทยง่ายมาก ภาษาไทย", { language: "th" }), "ภาษา|ไทย|ง่าย|มาก |ภาษา|ไทย");
  for (const text of ["ພາສາລາວງ່າຍ", "ខ្ញុំស្រលាញ់ភាសា", "မြန်မာဘာသာစကား"]) {
    const breaks = lineBreaks.breaks(text);
    assert.ok(breaks.length > 0, text);
    // Not inside a cluster: never before a mark.
    assert.ok(breaks.every(({ at }) => !/\p{M}/u.test(text[at])), text);
  }
});

test("Korean: syllable breaks are inside ones; none beside Latin letters, digits or after closing punctuation", () => {
  assert.equal(marked("가나 API를 3개 (가나) 사람(人)이 가나/다라"), "가·나 |API를 |3개 |(가·나) |사·람·(人)이 |가·나/|다·라");
  assert.equal(marked("가나다".normalize("NFD")), "가·나·다".normalize("NFD"));
  // Hanja: between ideographs, inside ones only in Korean.
  assert.equal(marked("漢字 가나", { language: "ko" }), "漢·字 |가·나");
  assert.equal(marked("漢字 가나"), "漢|字 |가·나");
});

// --- The engine with it -----------------------------------------------------

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };
const graphemes = new Intl.Segmenter("und", { granularity: "grapheme" });

// Full-width punctuation as a Japanese font has it: 10 wide, its ink in
// half of it; with halt, 5 wide, an opening bracket's ink moved back by 5,
// a middle dot's by 2.5.
const HALF = { "「": -5, "（": -5, "」": 0, "）": 0, "、": 0, "。": 0, "・": -2.5 };

function shape({ text, features = [] }) {
  const halt = features.includes("halt");
  return [...graphemes.segment(text)].map(({ segment, index }) => ({
    kind: "glyph", gid: 1, char: index, font, size: 10, ascent: 8, descent: 2, isSpace: segment === " ", x: 0,
    width: segment === " " ? 5 : segment === SOFT_HYPHEN ? 0 : halt && segment in HALF ? 5 : 10,
    ...(halt && HALF[segment] ? { dx: HALF[segment] } : {}),
  }));
}

// japanese and thai: those modifiers' params, before Justify or, with
// after, after it; letter, Center on a letter's.
function set(text, composer, {
  width = 40, lineBreak, language, hyphenation, justified = false, lastLine = false, wordGap, cjk, japanese, thai, after = false, letter,
} = {}) {
  const scripts = [
    ...(japanese ? [{ id: "japanese", enabled: true, params: japanese }] : []),
    ...(thai ? [{ id: "thai-word-gaps", enabled: true, params: thai }] : []),
    ...(letter ? [{ id: "center-on-letter", enabled: true, params: { letter } }] : []),
  ];
  const justifying = justified ? [{ id: "justify", enabled: true, params: { lastLine } }] : [];
  const style = {
    font, fontSize: 10, leading: 12, composer, lineBreak, language, hyphenation, wordGap, cjk,
    modifiers: after ? [...justifying, ...scripts] : [...scripts, ...justifying],
  };
  const frame = createFrame(0, 0, width, 1000);
  return compose({ paragraphs: [{ text, style }] }, frame, {
    checkFast: true, shape, lineBreaks, modifiers: { justify, japanese: japaneseModifier, "thai-word-gaps": thaiWordGaps, "center-on-letter": centerOnLetter },
  }).lines;
}

// Where a line's last visible item ends.
const inkEnd = (line) => Math.max(...line.items.filter((item) => !item.isSpace).map((item) => item.x + item.width));
// The widths of a line's expansions of a kind, as set: the room between the
// items either side.
const widths = (line, kind) => line.expansions.filter((e) => e.kind === kind).map((e) => {
  const before = line.items[e.after];
  const after = line.items.slice(e.after + 1).find((item) => !item.isSpace) ?? line.items[e.after + 1];
  return after.x - (before.x + before.width);
});
const gaps = (line) => widths(line, "word");

// Each line's text, up to where the next line starts.
const pieces = (lines, text) => lines.map((line, k) => text.slice(line.items[0].char, lines[k + 1]?.items[0].char ?? text.length));

for (const composer of ["paragraph", "single-line"]) {
  test(`${composer}: a slash, a dash and a word break, each its kind`, () => {
    const text = "aa/bb cc—dd";
    const lines = set(text, composer, { width: 30 });
    assert.deepEqual(pieces(lines, text), ["aa/", "bb ", "cc—", "dd"]);
    assert.deepEqual(lines.map((line) => line.break), ["char", "space", "dash", "end"]);
  });

  test(`${composer}: Japanese lines don't start with a closing bracket, a full stop or small kana`, () => {
    const text = "日本語の「文章」です。カァボン";
    const lines = set(text, composer, { width: 30 });
    const starts = pieces(lines, text).map((piece) => piece[0]);
    assert.ok(starts.every((c) => !"」。ァ".includes(c)), starts.join(""));
    assert.ok(lines.slice(0, -1).some((line) => line.break === "char"));
    // Normal lets small kana start a line.
    const normal = pieces(set("あいンァ", composer, { width: 30, lineBreak: "normal" }), "あいンァ");
    assert.deepEqual(normal, ["あいン", "ァ"]);
    const strict = pieces(set("あいンァ", composer, { width: 30 }), "あいンァ");
    assert.deepEqual(strict, ["あい", "ンァ"]);
    // A run too long for a line breaks anyway, as a last resort: inside.
    const run = set("ンァァァ", composer, { width: 20 });
    assert.deepEqual(pieces(run, "ンァァァ"), ["ンァ", "ァァ"]);
    assert.equal(run[0].break, "inside");
  });

  test(`${composer}: the Japanese modifier sets the strictness, over the paragraph's`, () => {
    const text = "あいンァ";
    assert.deepEqual(pieces(set(text, composer, { width: 30, japanese: { strictness: "normal" } }), text), ["あいン", "ァ"]);
    assert.deepEqual(pieces(set(text, composer, { width: 30, lineBreak: "normal", japanese: {} }), text), ["あい", "ンァ"]);
    // Loose: 々 may start a line.
    const marks = "人人々";
    assert.deepEqual(pieces(set(marks, composer, { width: 20, japanese: { strictness: "loose" } }), marks), ["人人", "々"]);
    assert.deepEqual(pieces(set(marks, composer, { width: 20, japanese: {} }), marks), ["人", "人々"]);
  });

  test(`${composer}: a quarter em between kanji or kana and Latin letters or digits, not at spaces or full width ones`, () => {
    const [line] = set("日本abc3か Ａ日 d", composer, { width: 200 });
    // 日本|abc3|か: two; Ａ is full width, and a space is a space.
    assert.deepEqual(widths(line, "mixed").map((w) => Math.round(w * 100) / 100), [2.5, 2.5]);
    assert.equal(line.meta.mixedSpace, 0.25);
    assert.equal(set("日本abc", composer, { width: 200, cjk: { autospace: false } })[0].expansions.filter((e) => e.kind === "mixed").length, 0);
    assert.ok(widths(set("日本abc", composer, { width: 200, japanese: { mixedSpacing: false } })[0], "mixed").every((w) => Math.abs(w) < 0.01));
    // None at a line's start or end: 日本 is 20 wide, abc 30.
    const lines = set("日本abc", composer, { width: 30 });
    assert.deepEqual(pieces(lines, "日本abc"), ["日本", "abc"]);
    assert.ok(lines.every((line) => line.expansions.every((e) => e.kind !== "mixed")));
  });

  test(`${composer}: justified Japanese stretches word spaces, then Japanese–Western spacing, then between kanji and kana`, () => {
    // ab cd日本語: 20 + 5 + 20 + 2.5 + 30 = 77.5 wide.
    const text = "ab cd日本語";
    const at = (width) => {
      const lines = set(text, composer, { width, justified: true, lastLine: true });
      assert.equal(lines.length, 1);
      const [space] = widths(lines[0], "space");
      const [mixed] = widths(lines[0], "mixed");
      const cjk = widths(lines[0], "cjk");
      assert.ok(Math.abs(inkEnd(lines[0]) - width) < 0.01, `ends at ${inkEnd(lines[0])}`);
      return [space, mixed, ...cjk].map((w) => Math.round(w * 1000) / 1000);
    };
    assert.deepEqual(at(80), [6.65, 2.5 + 0.85, 0, 0]);
    assert.deepEqual(at(85), [6.65, 5, 1.675, 1.675]);
    // Shrinking: the word space to 80% first, then the Japanese–Western spacing.
    assert.deepEqual(at(76.5), [4, 2.5, 0, 0]);
    assert.deepEqual(at(76), [4, 2, 0, 0]);
  });

  test(`${composer}: the Japanese and Thai modifiers set how far gaps stretch, before or after Justify`, () => {
    const stretches = (lines, kind) => lines[0].expansions.filter((e) => e.kind === kind).map((e) => e.stretch);
    for (const after of [false, true]) {
      // ab cd日本語 justified at 83 wide: 5.5 to fill, its word space 1.65,
      // its Japanese–Western spacing 2.5, the rest in its two gaps.
      const japaneseLines = set("ab cd日本語", composer, { width: 83, justified: true, lastLine: true, japanese: { gapMax: 0.1 }, after });
      assert.deepEqual(stretches(japaneseLines, "cjk"), [1, 1]);
      assert.deepEqual(widths(japaneseLines[0], "cjk").map((w) => Math.round(w * 1000) / 1000), [0.675, 0.675]);
      const thaiLines = set("ภาษา ไทยง่าย มาก", composer, { width: 108, language: "th", justified: true, thai: { max: 0.5 }, after });
      assert.deepEqual(stretches(thaiLines, "word"), [5]);
    }
    // Ragged, they don't stretch at all.
    assert.deepEqual(stretches(set("ab cd日本語", composer, { width: 200, japanese: { gapMax: 0.1 } }), "cjk"), [0, 0]);
    assert.deepEqual(stretches(set("ภาษาไทย", composer, { width: 200, language: "th", thai: { max: 0.5 } }), "word"), [0]);
  });

  test(`${composer}: punctuation at a line's end keeps its half em, dropped only when the line won't fit with it`, () => {
    // あいう、 is 40 wide, the comma's ink in its first 5.
    const text = "あいう、えお";
    const at = (width, japanese) => set(text, composer, { width, japanese });
    const kept = at(40);
    assert.deepEqual(pieces(kept, text), ["あいう、", "えお"]);
    assert.equal(kept[0].edge, "keep");
    assert.equal(kept[0].naturalWidth, 40);
    const dropped = at(38);
    assert.deepEqual(pieces(dropped, text), ["あいう、", "えお"]);
    assert.equal(dropped[0].edge, "drop");
    assert.equal(dropped[0].naturalWidth, 35);
    assert.equal(dropped[0].meta.lineEnd, "drop");
    // Too narrow even solid: the line breaks before う, which 、 can't start.
    assert.deepEqual(pieces(at(33), text), ["あい", "う、え", "お"]);
    // Hanging: the comma past the line's end.
    const hung = at(33, { hang: true });
    assert.deepEqual(pieces(hung, text), ["あいう、", "えお"]);
    assert.equal(hung[0].edge, "hang");
    assert.equal(hung[0].naturalWidth, 30);
    assert.equal(hung[0].items[3].x, 30);
    // JIS X 4051: a comma set solid even with room, a full stop's kept.
    assert.equal(at(40, { lineEnd: "jis" })[0].naturalWidth, 35);
    const stop = set("あいう。えお", composer, { width: 38, japanese: { lineEnd: "jis" } });
    assert.deepEqual(pieces(stop, "あいう。えお"), ["あい", "う。え", "お"]);
  });

  test(`${composer}: justified, word spaces shrink before a line's end drops its punctuation's half em`, () => {
    // あい うえ、 is 55 wide, its space 5, shrinking by 1 (to 80%).
    const text = "あい うえ、おか";
    const at = (width, justified) => set(text, composer, { width, justified })[0];
    assert.equal(at(54, true).edge, "keep");
    assert.equal(at(53, true).edge, "drop");
    // Ragged, nothing shrinks.
    assert.equal(at(54, false).edge, "drop");
  });

  test(`${composer}: a middle dot at a line's end keeps a quarter em each side, or drops both`, () => {
    // あいう・ is 40 wide, the dot's ink in the middle 5 of its 10.
    const text = "あいう・えお";
    const kept = set(text, composer, { width: 40 });
    assert.deepEqual(pieces(kept, text), ["あいう・", "えお"]);
    assert.equal(kept[0].naturalWidth, 40);
    const dropped = set(text, composer, { width: 36 });
    assert.deepEqual(pieces(dropped, text), ["あいう・", "えお"]);
    assert.equal(dropped[0].edge, "drop");
    assert.equal(dropped[0].naturalWidth, 35);
    // Its ink right after う, at 30: the glyph drawn 2.5 back, its ink 2.5
    // into it. Nothing before it to shrink, justified.
    const dot = dropped[0].items[3];
    assert.equal(dot.x, 30);
    assert.equal(dot.x + dot.dx, 27.5);
    assert.equal(dot.width, 5);
    const justified = set(text, composer, { width: 36, justified: true });
    assert.ok(!justified[0].expansions.some((e) => e.kind === "aki" && e.after === 2));
  });

  test(`${composer}: an opening bracket starting a line is set solid, keeps its half em, or keeps it on first lines`, () => {
    // 「あい」 then 「うえ」: each line one of them, 40 wide with their aki.
    const text = "「あい」「うえ」";
    const heads = (lineHead) => set(text, composer, { width: 42, japanese: lineHead && { lineHead } })
      .map((line) => line.items[0].x + (line.items[0].dx ?? 0));
    assert.deepEqual(heads(), [-5, -5]);
    assert.deepEqual(heads("solid"), [-5, -5]);
    assert.deepEqual(heads("half"), [0, 0]);
    assert.deepEqual(heads("first-half"), [0, -5]);
    // Where the bracket's ink starts: at the line's start, set solid.
    const [line] = set(text, composer, { width: 42 });
    assert.equal(line.items[0].width, 5);
  });

  test(`${composer}: justified, the space around middle dots shrinks first, then beside brackets; never after a full stop`, () => {
    // あ・い」う。え: 70 wide; the dot's 2.5 either side, the bracket's 5 after.
    const text = "あ・い」う。え";
    const at = (width) => {
      const [line] = set(text, composer, { width, justified: true, lastLine: true });
      return line.expansions.filter((e) => e.kind === "aki").map((e) => Math.round(widths(line, "aki")[line.expansions.filter((x) => x.kind === "aki").indexOf(e)] * 100) / 100);
    };
    assert.deepEqual(at(70), [0, 0, 0]);
    assert.deepEqual(at(67), [-1.5, -1.5, 0]);
    assert.deepEqual(at(63), [-2.5, -2.5, -2]);
    // Ragged, nothing shrinks: the line breaks instead.
    assert.ok(set(text, composer, { width: 67 }).length > 1);
  });

  test(`${composer}: anchor pins see an opening bracket's dropped aki on the fast path as built`, () => {
    // Center on a letter, with checkFast: both paths must agree.
    const text = "「ああ」「いい」「うう」";
    const lines = set(text, composer, { width: 45, letter: "い" });
    assert.ok(lines.length > 1);
  });

  test(`${composer}: with no word spaces, the gaps between kanji and kana stretch past their limit`, () => {
    const lines = set("日本語日本語", composer, { width: 80, justified: true, lastLine: true });
    assert.equal(lines.length, 1);
    assert.ok(Math.abs(inkEnd(lines[0]) - 80) < 0.01, `ends at ${inkEnd(lines[0])}`);
    assert.ok(Math.abs(lines[0].meta.cjkGap - 0.4) < 1e-9);
    // Not between Hangul syllables, nor beside punctuation.
    const [korean] = set("가나다라", composer, { width: 80, justified: true, lastLine: true });
    assert.ok(korean.expansions.every((e) => e.kind !== "cjk"));
    const [punctuated] = set("日、本「語」", composer, { width: 200 });
    assert.ok(punctuated.expansions.every((e) => e.kind !== "cjk"));
  });

  test(`${composer}: Thai breaks between words only`, () => {
    const text = "ภาษาไทยง่ายมาก";
    const lines = pieces(set(text, composer, { width: 40, language: "th" }), text);
    assert.deepEqual(lines.join(""), text);
    assert.ok(lines.length > 1);
    const words = new Set(["ภาษา", "ไทย", "ง่าย", "มาก"]);
    assert.ok(lines.every((line) => words.has(line) || [...words].some((a) => [...words].some((b) => line === a + b))), lines.join("|"));
  });

  test(`${composer}: justified Thai widens the gaps between its words`, () => {
    // ภาษา, ไทย, ง่าย and มาก are 40, 30, 30 and 30 wide (graphemes of 10).
    const text = "ภาษาไทยง่ายมาก ภาษาไทยง่ายมาก";
    const lines = set(text, composer, { width: 104, language: "th", justified: true });
    assert.deepEqual(pieces(lines, text), ["ภาษาไทยง่าย", "มาก ภาษาไทย", "ง่ายมาก"]);
    // 100 wide, 4 to fill: 2 in each gap.
    assert.deepEqual(gaps(lines[0]).map((w) => Math.round(w * 100) / 100), [2, 2]);
    assert.ok(Math.abs(lines[0].meta.wordGap - 0.2) < 1e-9);
    for (const line of lines.slice(0, -1)) assert.ok(Math.abs(inkEnd(line) - 104) < 0.01, `${line.start}: ends at ${inkEnd(line)}`);
    // The last line isn't justified, nor are lines without Justify.
    assert.ok(gaps(lines.at(-1)).every((w) => Math.abs(w) < 0.01));
    assert.ok(set(text, composer, { width: 104, language: "th" }).every((line) => gaps(line).every((w) => Math.abs(w) < 0.01)));
  });

  test(`${composer}: Thai Distributed widens the gaps between letters as much as between words`, () => {
    // ภาษาไทยง่าย: ten graphemes of 10, so nine gaps, two between words, in
    // 104: 4/9 each.
    const text = "ภาษาไทยง่ายมาก ภาษาไทยง่ายมาก";
    const lines = set(text, composer, { width: 104, language: "th", justified: true, thai: { distribute: true } });
    assert.deepEqual(pieces(lines, text)[0], "ภาษาไทยง่าย");
    const all = [...gaps(lines[0]), ...widths(lines[0], "cluster")];
    assert.equal(all.length, 9);
    for (const w of all) assert.ok(Math.abs(w - 4 / 9) < 1e-6, w);
    assert.ok(Math.abs(inkEnd(lines[0]) - 104) < 0.01);
    // Off, as before: no gaps inside words.
    assert.deepEqual(widths(set(text, composer, { width: 104, language: "th", justified: true })[0], "cluster"), []);
  });

  test(`${composer}: a Thai line's word space stretches before its word gaps`, () => {
    // ภาษา ไทยง่าย: 105 wide, the space 5, which stretches a third of itself.
    const text = "ภาษา ไทยง่าย มาก";
    const [first] = set(text, composer, { width: 106, language: "th", justified: true });
    assert.ok(Math.abs(widths(first, "space")[0] - 6) < 0.01);
    assert.ok(gaps(first).every((w) => Math.abs(w) < 0.01));
    const [wider] = set(text, composer, { width: 108, language: "th", justified: true });
    assert.ok(Math.abs(widths(wider, "space")[0] - 5 * 1.33) < 0.01);
    assert.ok(Math.abs(gaps(wider)[0] - (3 - 5 * 0.33)) < 0.01);
  });

  test(`${composer}: with no word spaces, word gaps stretch past their limit`, () => {
    const text = "ภาษาไทยภาษาไทย";
    const [first] = set(text, composer, { width: 80, language: "th", justified: true, wordGap: { max: 0.1 } });
    assert.ok(Math.abs(inkEnd(first) - 80) < 0.01, `ends at ${inkEnd(first)}`);
  });

  test(`${composer}: no break inside a cluster`, () => {
    // "fi" as one item: a break between f and i has no item to start there.
    const ligated = ({ text }) => shape({ text }).filter((item) => text[item.char] !== "i" || text[item.char - 1] !== "f");
    const text = "日fi日";
    const frame = createFrame(0, 0, 20, 1000);
    const style = { font, fontSize: 10, leading: 12, composer, modifiers: [] };
    const lines = compose({ paragraphs: [{ text, style }] }, frame, { checkFast: true, shape: ligated, lineBreaks }).lines;
    assert.ok(lines.every((line) => line.items[0].char !== 2));
  });

  test(`${composer}: a forced line break still ends the line, unstretched`, () => {
    const text = `aa bb${LINE_SEPARATOR}cc`;
    const lines = set(text, composer, { width: 100 });
    assert.deepEqual(pieces(lines, text), [`aa bb${LINE_SEPARATOR}`, "cc"]);
    assert.equal(lines[0].break, "line-end");
  });

  test(`${composer}: a soft hyphen breaks with a hyphen, hyphenation on or off`, () => {
    const text = `aaa${SOFT_HYPHEN}bbb`;
    for (const enabled of [false, true]) {
      const lines = set(text, composer, { width: 40, hyphenation: { enabled } });
      assert.deepEqual(pieces(lines, text), [`aaa${SOFT_HYPHEN}`, "bbb"]);
      assert.equal(lines[0].break, "hyphen");
    }
  });

  test(`${composer}: a soft hyphen starting a word keeps it whole`, () => {
    const text = `aaa ${SOFT_HYPHEN}bbbbbb`;
    const lines = set(text, composer, { width: 70, hyphenation: { enabled: true } });
    assert.deepEqual(pieces(lines, text), ["aaa ", `${SOFT_HYPHEN}bbbbbb`]);
  });
}

test("push in first: neither composer pushes out a character a line takes by shrinking", () => {
  // くけこさ あい is 65 wide, 64 with its space shrunk to 80%.
  const text = "くけこさ あい かき かき";
  const at = (adjust, composer = "paragraph") => pieces(set(text, composer, { width: 64, justified: true, japanese: adjust ? { adjust } : {} }), text);
  assert.deepEqual(at("push-in-first"), ["くけこさ あい ", "かき かき"]);
  assert.deepEqual(at(), ["くけこさ あい ", "かき かき"], "the modifier's default");
  assert.deepEqual(at("cost"), ["くけこさ あ", "い かき かき"]);
  assert.deepEqual(at("push-in-first", "single-line"), ["くけこさ あい ", "かき かき"]);
  assert.deepEqual(at("cost", "single-line"), ["くけこさ あ", "い かき かき"]);
});

test("without options.lineBreaks, nothing changes: no break after a slash", () => {
  // aa/bb is 50 wide: it breaks only as a last resort, as far in as fits.
  const text = "aa/bb cc";
  const frame = createFrame(0, 0, 40, 1000);
  const style = { font, fontSize: 10, leading: 12, composer: "single-line", modifiers: [] };
  const lines = compose({ paragraphs: [{ text, style }] }, frame, { shape }).lines;
  assert.deepEqual(pieces(lines, text), ["aa/b", "b cc"]);
  assert.equal(lines[0].break, "inside");
});
