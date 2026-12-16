// Engine tests, with a stand-in shaper: letters 10 wide, spaces 5, one item
// per character. Run with: node tests/engine.test.mjs

import { test } from "node:test";
import assert from "node:assert/strict";
import { compose, createFrame, ellipse, rectangle, runsOf } from "../src/engine.js";
import modifierList from "../modifiers/index.js";
import { naturalCenters } from "../modifiers/util.js";
import ragNoWordOnAir from "../modifiers/rag-no-word-on-air.js";
import softJustify from "../modifiers/soft-justify.js";
import ragPattern from "../modifiers/rag-pattern.js";
import centerVerse from "../modifiers/center-verse.js";

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };

const near = (actual, expected) => assert.ok(Math.abs(actual - expected) < 1e-6, `${actual} ≠ ${expected}`);
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));

// ligatures: char indices whose character merges into the item before it.
function shapeWith(ligatures = new Set()) {
  return ({ text }) => {
    const items = [];
    [...text].forEach((char, k) => {
      const width = char === " " ? 5 : char === "-" ? 5 : char === "\u00AD" ? 0 : 10;
      if (ligatures.has(k)) {
        items[items.length - 1].width += width;
        return;
      }
      items.push({ kind: "glyph", gid: 0, char: k, font, size: 10, width, ascent: 8, descent: 2, isSpace: char === " ", x: 0 });
    });
    return items;
  };
}

function setLines(text, { width = 100, frame: frameOptions, modifiers = [], shape = shapeWith(), hyphenate, ...style } = {}) {
  const paragraphs = text.split("\n").map((t) => ({
    text: t,
    style: { font, fontSize: 10, leading: 12, modifiers: modifiers.map((m) => (typeof m === "string" ? { id: m, enabled: true, params: {} } : { enabled: true, params: {}, ...m })), ...style },
  }));
  return compose({ paragraphs }, createFrame(0, 0, width, 1000, frameOptions), { checkFast: true, shape, hyphenate, modifiers: registry }).lines;
}

// The text of a line, with an added hyphen shown.
function lineText(text, line) {
  return line.items.map((item) => (item.char < 0 ? "-" : text[item.char])).join("").trimEnd();
}

test("hyphenation breaks a word and adds a hyphen", () => {
  const text = "aaaa bbbbbbbbbb";
  const hyphenate = () => [10]; // bbbbb-bbbbb
  const on = setLines(text, { hyphenate, hyphenation: { enabled: true } });
  assert.deepEqual(on.map((l) => lineText(text, l)), ["aaaa bbbbb-", "bbbbb"]);
  assert.equal(on[0].break, "hyphen");
  const off = setLines(text, { hyphenate });
  assert.deepEqual(off.map((l) => lineText(text, l)), ["aaaa", "bbbbbbbbbb"]);
});

test("auto leading is 120% of the size, or the paragraph style's autoLeading", () => {
  const text = "aaaa bbbb cccc dddd";
  const gaps = (style) => {
    const lines = compose({ paragraphs: [{ text, style: { font, fontSize: 10, leading: "auto", ...style } }] },
      createFrame(0, 0, 50, 1000), { checkFast: true, shape: shapeWith() }).lines;
    return lines.slice(1).map((line, k) => Math.round((line.baseline - lines[k].baseline) * 1000) / 1000);
  };
  assert.deepEqual(gaps({}), [12, 12, 12]);
  assert.deepEqual(gaps({ autoLeading: 1.5 }), [15, 15, 15]);
  // Not a number above 0: 120%.
  assert.deepEqual(gaps({ autoLeading: 0 }), [12, 12, 12]);
  // A fixed leading isn't changed.
  assert.deepEqual(gaps({ leading: 11, autoLeading: 1.5 }), [11, 11, 11]);
});

test("hyphenation.language hyphenates the paragraph's text in another language, but runs in one of their own", () => {
  const text = "aaaa bbbbbbbbbb";
  const asked = [];
  const hyphenate = (t, language) => {
    asked.push(language);
    return language === "fi" ? [10] : [];
  };
  const set = (style, runs) => compose({ paragraphs: [{ text, runs, style: { font, fontSize: 10, leading: 12, ...style } }] },
    createFrame(0, 0, 100, 1000), { checkFast: true, shape: shapeWith(), hyphenate }).lines.map((l) => lineText(text, l));
  // In English, it has no points; in Finnish, bbbbb-bbbbb.
  assert.deepEqual(set({ language: "en", hyphenation: { enabled: true } }), ["aaaa", "bbbbbbbbbb"]);
  assert.deepEqual(asked, ["en"]);
  asked.length = 0;
  assert.deepEqual(set({ language: "en", hyphenation: { enabled: true, language: "fi" } }), ["aaaa bbbbb-", "bbbbb"]);
  assert.deepEqual(asked, ["fi"]);
  // With no language of its own, the same.
  assert.deepEqual(set({ hyphenation: { enabled: true, language: "fi" } }), ["aaaa bbbbb-", "bbbbb"]);
  // A run in a language of its own keeps it: the b's in German aren't hyphenated.
  asked.length = 0;
  assert.deepEqual(set({ language: "en", hyphenation: { enabled: true, language: "fi" } }, [{ start: 5, end: 15, language: "de" }]), ["aaaa", "bbbbbbbbbb"]);
  assert.deepEqual(new Set(asked), new Set(["fi", "de"]));
});

test("a line may end after a dash between two words, before hyphenating", () => {
  const text = "aaaa bbbb—cccccc";
  const hyphenate = () => [12]; // cc-cccc
  const lines = setLines(text, { hyphenate, hyphenation: { enabled: true } });
  assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaaa bbbb—", "cccccc"]);
  assert.equal(lines[0].break, "dash");
  // Not after a dash with a space beside it: that breaks at the space.
  const spaced = "aaaa bbbb —cccccc";
  assert.deepEqual(setLines(spaced).map((l) => lineText(spaced, l)), ["aaaa bbbb", "—cccccc"]);
});

test("rag no word on air moves a word on air down to the line below, on either composer", () => {
  // Without it, "fff" ends the second line beyond the end of the last.
  const text = "aaa bbb ccc dddd eee fff gg hhhh i";
  const modifiers = { ...registry, [ragNoWordOnAir.id]: ragNoWordOnAir };
  for (const composer of ["paragraph", "single-line"]) {
    const set = (stack) => compose({ paragraphs: [{ text, style: { font, fontSize: 10, leading: 12, composer, modifiers: stack } }] },
      createFrame(0, 0, 120, 1000), { checkFast: true, shape: shapeWith(), modifiers }).lines.map((l) => lineText(text, l));
    assert.deepEqual(set([]), ["aaa bbb ccc", "dddd eee fff", "gg hhhh i"]);
    assert.deepEqual(set([{ id: "rag-no-word-on-air", enabled: true, params: {} }]), ["aaa bbb ccc", "dddd eee", "fff gg hhhh i"]);
  }
});

test("soft justify stretches a line that ends short of the zone to its edge, as far as the settings allow, and leaves the rest", () => {
  // 100 wide, a 20 pt zone: "aaa bbb" (65) is stretched toward 80; "aaaa
  // bbbb" (85) and "cccccccccc" (100) end in the zone; the last line stays.
  const text = "aaa bbb cccccccccc aaaa bbbb cccccccccc";
  const ends = (max) => compose({ paragraphs: [{ text, style: { font, fontSize: 10, leading: 12, wordSpacing: { min: 1, desired: 1, max },
    modifiers: [{ id: "soft-justify", enabled: true, params: { zone: 20 } }] } }] },
  createFrame(0, 0, 100, 1000), { checkFast: true, shape: shapeWith(), modifiers: { [softJustify.id]: softJustify } }).lines
    .map((l) => { const last = l.items.findLast((item) => !item.isSpace); return Math.round((last.x + last.width) * 100) / 100; });
  assert.deepEqual(ends(10), [80, 100, 85, 100]);
  assert.deepEqual(ends(2), [70, 100, 85, 100]); // one space of 5 may only double
});

test("rag pattern: each line's band from the pattern, repeating; reaching past the target costs Strength's penalty", () => {
  const set = (pattern, zone, strength) => compose({ paragraphs: [{ text: "aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk", style: { font, fontSize: 10, leading: 12,
    wordSpacing: { min: 0.5, desired: 1, max: 10 }, modifiers: [{ id: "soft-justify", enabled: true, params: { zone } },
      { id: "rag-pattern", enabled: true, params: { pattern, strength } }] } }] },
  createFrame(0, 0, 100, 1000), { checkFast: true, shape: shapeWith(), modifiers: { [softJustify.id]: softJustify, [ragPattern.id]: ragPattern } }).lines;
  const ends = (lines) => lines.slice(0, -1).map((l) => { const last = l.items.findLast((item) => !item.isSpace); return Math.round(last.x + last.width); });
  const pattern = [0, 20, 10];
  // At 0%: each line's zone its target plus 4, and a line may reach past its target.
  const free = set("0, 20 10", 4, 0);
  assert.deepEqual(free.slice(0, 3).map((l) => l.ragZone), [4, 24, 14]);
  assert.ok(ends(free).some((end, k) => end > 100 - pattern[k % 3]), `some past: ${ends(free)}`);
  // At 100%: none does, and each ends in its band.
  ends(set("0, 20 10", 4, 100)).forEach((end, k) =>
    assert.ok(end <= 100 - pattern[k % 3] && end >= 100 - pattern[k % 3] - 4, `line ${k} ends at ${end}`));
  // With no band, each line is justified to its pattern's width.
  const exact = ends(set("0, 20 10", 0, 100));
  assert.deepEqual(exact, [100, 80, 90, 100, 80, 90].slice(0, exact.length));
});

test("last line too: justify, semi justify, soft justify and rag pattern set a paragraph's last line as the others", () => {
  // "aaa bbb cc", natural 90 in 100: ragged as a last line, unless lastLine.
  const end = (id, params, above = []) => {
    const [line] = compose({ paragraphs: [{ text: "aaa bbb cc", style: { font, fontSize: 10, leading: 12, wordSpacing: { min: 0.5, desired: 1, max: 10 },
      modifiers: [...above, { id, enabled: true, params }] } }] }, createFrame(0, 0, 100, 1000),
    { checkFast: true, shape: shapeWith(), modifiers: { ...registry, [softJustify.id]: softJustify, [ragPattern.id]: ragPattern } }).lines;
    const last = line.items.findLast((item) => !item.isSpace);
    return Math.round(last.x + last.width);
  };
  assert.deepEqual([false, true].map((lastLine) => end("semi-justify", { lastLine })), [90, 100]);
  assert.deepEqual([false, true].map((lastLine) => end("justify", { lastLine })), [90, 100]);
  assert.deepEqual([false, true].map((lastLine) => end("soft-justify", { zone: 5, lastLine })), [90, 95]);
  // And its zone is costed and shown on it: line.ragLastLine.
  const lastOf = (lastLine) => compose({ paragraphs: [{ text: "aaa bbb ccc ddd", style: { font, fontSize: 10, leading: 12,
    modifiers: [{ id: "soft-justify", enabled: true, params: { zone: 5, lastLine } }] } }] }, createFrame(0, 0, 100, 1000),
  { checkFast: true, shape: shapeWith(), modifiers: { ...registry, [softJustify.id]: softJustify } }).lines.at(-1);
  assert.deepEqual([false, true].map((lastLine) => Boolean(lastOf(lastLine).ragLastLine)), [false, true]);
  assert.ok(lastOf(true).cost > lastOf(false).cost, "a short last line costs with Last line too");
  assert.deepEqual([false, true].map((lastLine) => end("rag-pattern", { pattern: "4", strength: 100, lastLine },
    [{ id: "soft-justify", enabled: true, params: { zone: 2 } }])), [90, 94]); // to its band, 4–6 short
});

test("rag shaper and rag pattern take their zone from soft justify above them", () => {
  const zones = (stack) => compose({ paragraphs: [{ text: "aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll mmm nnn ooo ppp", style: { font, fontSize: 10, leading: 12,
    modifiers: stack.map(([id, params]) => ({ id, enabled: true, params })) } }] }, createFrame(0, 0, 100, 1000),
  { checkFast: true, shape: shapeWith(), modifiers: { ...registry, [softJustify.id]: softJustify, [ragPattern.id]: ragPattern } }).lines.slice(0, 3).map((l) => l.ragZone);
  // Rag pattern's band: 6 alone, or soft justify's 3, beyond each target.
  assert.deepEqual(zones([["rag-pattern", { pattern: "0 12" }]]), [6, 18, 6]);
  assert.deepEqual(zones([["soft-justify", { zone: 3 }], ["rag-pattern", { pattern: "0 12" }]]), [3, 15, 3]);
  // Rag shaper's ramp from 30 at the start down to its middle zone: 6 alone, or soft justify's 3.
  const ramp = { endZone: 30, ramp: 50, end: false };
  assert.deepEqual(zones([["rag-shaper", ramp]]), [30, 18, 6]);
  assert.deepEqual(zones([["soft-justify", { zone: 3 }], ["rag-shaper", ramp]]), [30, 16.5, 3]);
});

test("rag shaper's forms and ramp: the zone from the first line to the one before the last", () => {
  const zones = (form, ramp, ends = {}) => compose({ paragraphs: [{ text: "aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll mmm nnn ooo ppp qqq rrr sss ttt uuu vvv www xxx yyy zzz", style: { font, fontSize: 10, leading: 12,
    modifiers: [{ id: "rag-shaper", enabled: true, params: { form, ramp, endZone: 30, shape: 0, ...ends } }] } }] }, createFrame(0, 0, 100, 1000),
  { checkFast: true, shape: shapeWith(), modifiers: registry }).lines.slice(0, -1).map((l) => Math.round(l.ragZone));
  // 8 lines before the last, from 30 at the ends to the middle zone, 6 alone.
  assert.deepEqual(zones("round", 50), [30, 13, 8, 6, 6, 8, 13, 30]); // a half circle
  assert.deepEqual(zones("d", 50), [30, 23, 16, 9, 9, 16, 23, 30]); // an arrow
  assert.deepEqual(zones("d", 100, { start: false }), [6, 9, 13, 16, 20, 23, 27, 30]); // lines get shorter
  assert.deepEqual(zones("d", 100, { end: false }), [30, 27, 23, 20, 16, 13, 9, 6]); // longer
  assert.deepEqual(zones("hourglass", 50), [6, 13, 20, 27, 27, 20, 13, 6]);
  assert.deepEqual(zones("d", 25), [30, 16, 6, 6, 6, 6, 16, 30]); // a D: the ramps a quarter of the lines in
});

test("soft justify with center on a word space: each end held if it fits, on its own", () => {
  // "a bbb cc" (70) in 100, its second space at the axis, 50: soft justify's
  // ends at 10 and 90, but "a bbb" can't shrink to 40 before the axis. The end
  // still can be met, and is; the start is dropped, at no cost.
  const [line] = compose({ paragraphs: [{ text: "a bbb cc", style: { font, fontSize: 10, leading: 12, wordSpacing: { min: 1, desired: 1, max: 10 },
    modifiers: [{ id: "soft-justify", enabled: true, params: { zone: 20, lastLine: true } }, { id: "center-on-word-space", enabled: true, params: {} }] } }] },
  createFrame(0, 0, 100, 1000), { checkFast: true, shape: shapeWith(), modifiers: { ...registry, [softJustify.id]: softJustify } }).lines;
  const last = line.items.findLast((item) => !item.isSpace);
  assert.equal(Math.round(last.x + last.width), 90);
  assert.equal(line.meta.dropped, "start");
  assert.ok(line.cost < 1e6, `cost ${line.cost}`);
});

test("hyphenation zone: no hyphen where the line without it is ragged by less; the paragraph composer weighs it", () => {
  // "aaaa" leaves 60 of 100; "aaaa bbbbb-" fills it.
  const text = "aaaa bbbbbbbbbb";
  const hyphenate = () => [10];
  const set = (zone, composer = "single-line", penalty = 50) =>
    setLines(text, { composer, hyphenate, hyphenation: { enabled: true, zone, penalty } }).map((l) => lineText(text, l));
  assert.deepEqual(set(0), ["aaaa bbbbb-", "bbbbb"]);
  assert.deepEqual(set(50), ["aaaa bbbbb-", "bbbbb"]);
  assert.deepEqual(set(70), ["aaaa", "bbbbbbbbbb"]);
  // The paragraph composer has it too, as InDesign's does, whatever its
  // documentation says, but as a cost: a hyphen the zone rules out counts
  // its penalty twice. At 120, "aaaa", 60 short, costs more than one
  // hyphen's penalty, less than two.
  assert.deepEqual(set(50, "paragraph", 120), ["aaaa bbbbb-", "bbbbb"]);
  assert.deepEqual(set(70, "paragraph", 120), ["aaaa", "bbbbbbbbbb"]);
  assert.deepEqual(set(70, "paragraph"), ["aaaa bbbbb-", "bbbbb"]);
  // "aa bb cc" leaves 30; a justified line leaves none, so the zone doesn't
  // apply.
  const other = "aa bb cc dddddddddd";
  const lines = (options) => setLines(other, { hyphenate: () => [11], ...options }).map((l) => lineText(other, l));
  assert.deepEqual(lines({ hyphenation: { enabled: true, zone: 35 } }), ["aa bb cc", "dddddddddd"]);
  assert.deepEqual(lines({ hyphenation: { enabled: true, zone: 25 } }), ["aa bb cc dd-", "dddddddd"]);
  assert.deepEqual(lines({ modifiers: ["justify"], hyphenation: { enabled: true, zone: 35 } }), ["aa bb cc dd-", "dddddddd"]);
});

test("a line breaks after a run of spaces, not inside it, in either composer", () => {
  // "aaaaaaa  bbbbb": the two spaces stay on the first line, whose end they hang past.
  const text = "aaaaaaa  bbbbb";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer });
    assert.deepEqual(lines.map((line) => line.items[0].char), [0, 9], composer);
  }
});

test("a soft hyphen breaks with a hyphen, hyphenation on or off, and is the only break in its word", () => {
  const shy = "\u00AD";
  const show = (text, lines) => lines.map((l) => lineText(text, l).replaceAll(shy, ""));
  // "aaaa bbb-" is 80 wide; the soft hyphen itself has no width.
  const text = `aaaa bbb${shy}ccccc`;
  for (const enabled of [false, true]) {
    for (const composer of ["single-line", "paragraph"]) {
      const lines = setLines(text, { composer, hyphenate: () => [10], hyphenation: { enabled } });
      // Not at the hyphenator's bbb-c|cccc, which would fill the line more.
      assert.deepEqual(show(text, lines), ["aaaa bbb-", "ccccc"], `${composer} ${enabled}`);
      assert.equal(lines[0].break, "hyphen");
    }
  }
  // Where it doesn't break, it takes no room and gets no hyphen.
  const one = setLines(text, { width: 200 });
  assert.deepEqual(show(text, one), ["aaaa bbbccccc"]);
  assert.equal(one[0].items.at(-1).x + 10, 125);
  // One starting a word keeps it whole.
  const whole = `aaaa ${shy}bbbbbbbb`;
  const lines = setLines(whole, { hyphenate: () => [9], hyphenation: { enabled: true } });
  assert.deepEqual(show(whole, lines), ["aaaa", "bbbbbbbb"]);
  assert.deepEqual(show("aaaa bbbbbbbb", setLines("aaaa bbbbbbbb", { hyphenate: () => [8], hyphenation: { enabled: true } })), ["aaaa bbb-", "bbbbb"]);
});

test("hyphenation honors the minimum letters before and after", () => {
  const text = "aaaa bbbbbbbbbb";
  const hyphenate = () => [10];
  const lines = setLines(text, { hyphenate, hyphenation: { enabled: true, minAfter: 6 } });
  assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaaa", "bbbbbbbbbb"]);
});

test("short last line right: a last line shorter than half the width flush right, else left", () => {
  const ends = (text) => compose({ paragraphs: [{ text, style: { font, fontSize: 10, leading: 12,
    modifiers: [{ id: "short-last-line-to-end", enabled: true, params: {} }, { id: "align-center", enabled: true, params: {} }] } }] },
  createFrame(0, 0, 100, 1000), { checkFast: true, shape: shapeWith(), modifiers: registry }).lines.map((line) => {
    const items = line.items.filter((item) => !item.isSpace);
    return [items[0].x, items.at(-1).x + items.at(-1).width].map(Math.round);
  });
  // "aaaa bbbb" (85) centered by Center, below it in the stack; then the last line.
  assert.deepEqual(ends("aaaa bbbb cccc dd"), [[8, 93], [0, 65]]); // 65: flush left
  assert.deepEqual(ends("aaaa bbbb cc"), [[8, 93], [80, 100]]); // 20: flush right
});

test("hyphenation: the last word kept whole unless lastWord", () => {
  // Punctuation after the last word doesn't make it any less the last.
  const text = "aaaa bbbbbbbbbb.";
  const set = (lastWord) => setLines(text, { hyphenate: () => [10], hyphenation: { enabled: true, lastWord } }).map((l) => lineText(text, l));
  assert.ok(set(true).some((line) => line.endsWith("-")), `hyphenated: ${set(true)}`);
  assert.ok(set(false).every((line) => !line.endsWith("-")), `not hyphenated: ${set(false)}`);
});

test("a hyphenation point inside a ligature breaks it: each side shaped on its own", () => {
  // Characters 9 and 10 make one item, the point between them.
  const text = "aaaa bbbbbbbbbb";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer, hyphenate: () => [10], hyphenation: { enabled: true }, shape: shapeWith(new Set([10])) });
    assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaaa bbbbb-", "bbbbb"], composer);
    // The pieces' characters are the paragraph's, the hyphen's -1.
    assert.deepEqual(lines[0].items.slice(-2).map((item) => item.char), [9, -1]);
    assert.deepEqual(lines[1].items.map((item) => item.char), [10, 11, 12, 13, 14]);
    assert.equal(lines[1].items[0].width, 10, "no longer the ligature's width");
  }
});

test("the hyphen limit stops a run of hyphenated lines", () => {
  const text = "cccccccccccccccccccccccccccccccccccccccc";
  const hyphenate = () => [8, 16, 24, 32];
  const breaks = (limit) => setLines(text, { width: 90, hyphenate, hyphenation: { enabled: true, limit } }).map((l) => l.break);
  assert.deepEqual(breaks(0), ["hyphen", "hyphen", "hyphen", "hyphen", "end"]);
  // Then the word, too long for a line, breaks without a hyphen.
  assert.deepEqual(breaks(2).slice(0, 3), ["hyphen", "hyphen", "inside"]);
});

for (const composer of ["single-line", "paragraph"]) {
  test(`${composer}: a word too long for its line breaks between clusters, as a last resort`, () => {
    // The URL is 300 wide: it starts its own line, and fills each it's on.
    const text = "see example.com/a/very/long/path.";
    const lines = setLines(text, { composer });
    const pieces = lines.map((line) => lineText(text, line));
    assert.equal(pieces.join(""), text.replace(" ", ""));
    assert.equal(pieces[0], "see");
    assert.ok(lines.every((line) => !line.meta.overflow));
    assert.ok(lines.slice(1, -1).every((line) => line.break === "inside" && line.items.length === 10), pieces.join("|"));
    // Not before the full stop, which isn't left alone on the last line.
    assert.notEqual(pieces.at(-1), ".");
  });

  test(`${composer}: last-resort breaks keep a ligature, and joining letters, whole`, () => {
    // 12 a's, the 6th joined to the 5th: the first line ends before it.
    const ligated = setLines("aaaaaaaaaaaa", { composer, width: 50, shape: shapeWith(new Set([5])) });
    assert.deepEqual(ligated.map((line) => line.items.map((item) => item.char)[0]), [0, 4, 9]);
    // Arabic letters join: the word overflows rather than break.
    const arabic = setLines("كتابكتابكتاب", { composer, width: 50 });
    assert.equal(arabic.length, 1);
    assert.equal(arabic[0].meta.overflow, true);
  });
}

test("a break penalty of 10000 forbids the break unless nothing else fits", () => {
  // "a b cc dd": without Bind short words the first line ends at "b".
  const text = "aa a bb cc";
  const plain = setLines(text, { width: 50 });
  assert.equal(lineText(text, plain[0]), "aa a");
  const bound = setLines(text, { width: 50, modifiers: ["bind-short-words"] });
  assert.equal(lineText(text, bound[0]), "aa");
  assert.equal(lineText(text, bound[1]), "a bb");
});

test("avoid runts brings a word down to a lone last word, on either composer", () => {
  // Letters 10 wide, spaces 5: "aaa bbb ccc" fills a line of 100.
  const text = "aaa bbb ccc d";
  const set = (modifiers, composer) => setLines(text, { composer, modifiers }).map((l) => lineText(text, l));
  for (const composer of ["single-line", "paragraph"]) {
    assert.deepEqual(set([], composer), ["aaa bbb ccc", "d"], composer);
    assert.deepEqual(set(["avoid-runts"], composer), ["aaa bbb", "ccc d"], composer);
    // Two words, but fewer than 6 characters: three come down.
    assert.deepEqual(set([{ id: "avoid-runts", params: { minChars: 6 } }], composer), ["aaa", "bbb ccc d"], composer);
    // A penalty that only discourages: the paragraph composer weighs it.
    assert.deepEqual(set([{ id: "avoid-runts", params: { penalty: 0 } }], composer), ["aaa bbb ccc", "d"], composer);
  }
});

test("avoid runts may squeeze the last line to take a runt up, on either composer", () => {
  // At 80% word spacing, the eight spaces shrink 8: "i" needs 10.
  const text = "aa bb cc dd ee ff gg hh i";
  const set = (params, composer, more = {}) => setLines(text, { width: 200, composer, ...more, modifiers: ["justify", { id: "avoid-runts", params }] })
    .map((l) => lineText(text, l));
  const letters = { letterSpacing: { min: -0.02, desired: 0, max: 0.02 } };
  for (const composer of ["single-line", "paragraph"]) {
    assert.deepEqual(set({}, composer), ["aa bb cc dd ee ff gg", "hh i"], composer);
    assert.deepEqual(set({ squeezeWords: 5 }, composer), ["aa bb cc dd ee ff gg hh i"], composer);
    assert.deepEqual(set({ squeezeLetters: 5 }, composer, letters), ["aa bb cc dd ee ff gg hh i"], composer);
    // Before Justify in the stack too: its limits keep the squeeze.
    const before = setLines(text, { width: 200, composer, modifiers: [{ id: "avoid-runts", params: { squeezeWords: 5 } }, "justify"] });
    assert.deepEqual(before.map((l) => lineText(text, l)), ["aa bb cc dd ee ff gg hh i"], composer);
    // Too much to squeeze: brought down as before.
    const longer = "aa bb cc dd ee ff gg hh ii jj";
    const down = setLines(longer, { width: 200, composer, modifiers: ["justify", { id: "avoid-runts", params: { squeezeWords: 50 } }] });
    assert.deepEqual(down.map((l) => lineText(longer, l)), ["aa bb cc dd ee ff gg hh", "ii jj"], composer);
  }
});

test("avoid runts counts a hyphenated word's end as a word, and leaves a runt that can't be helped", () => {
  const hyphenate = () => [13]; // dddd-dddd
  const set = (text, modifiers) => setLines(text, { width: 120, hyphenate, hyphenation: { enabled: true }, modifiers }).map((l) => lineText(text, l));
  // "aa bb cc dddd-" fills the line, leaving "dddd" alone, as "aa bb cc" would
  // "dddddddd"; "aa bb" leaves two words.
  assert.deepEqual(set("aa bb cc dddddddd", []), ["aa bb cc dddd-", "dddd"]);
  assert.deepEqual(set("aa bb cc dddddddd", ["avoid-runts"]), ["aa bb", "cc dddddddd"]);
  // Every break leaves one word alone: forbidden all, the lines are as without it.
  const text = "aaaa bbbbbbbbbb";
  const alone = (modifiers) => setLines(text, { hyphenate: () => [10], hyphenation: { enabled: true }, modifiers }).map((l) => lineText(text, l));
  assert.deepEqual(alone(["avoid-runts"]), alone([]));
  // One word in the paragraph: nothing to bring down.
  assert.deepEqual(setLines("aaa", { modifiers: ["avoid-runts"] }).map((l) => lineText("aaa", l)), ["aaa"]);
});

// No line over max characters, trailing spaces left out, from ctx.startChar.
const maxChars = (max) => ({
  id: `max-chars-${max}`,
  breakPenalty(candidate, ctx) {
    return ctx.text.slice(ctx.startChar, candidate.char).trimEnd().length > max ? 10000 : 0;
  },
});

test("forbidden breaks don't count toward the paragraph composer's shorter lines", () => {
  // Every break near the frame's width is forbidden, the ones well before allowed.
  registry["max-chars-7"] = maxChars(7);
  const text = "aaa bbb ccc ddd eee fff ggg hhh iii jjj kkk lll";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { width: 1000, composer, modifiers: ["max-chars-7"] });
    assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaa bbb", "ccc ddd", "eee fff", "ggg hhh", "iii jjj", "kkk lll"], composer);
  }
});

test("max chars: no line over the limit, spaces inside it and an added hyphen counted", () => {
  const set = (text, options = {}) => setLines(text, { width: 1000, modifiers: [{ id: "max-chars", params: { maxChars: 7 } }], ...options })
    .map((line) => lineText(text, line));
  for (const composer of ["single-line", "paragraph"]) {
    assert.deepEqual(set("aaa bbb ccc ddd", { composer }), ["aaa bbb", "ccc ddd"], composer);
  }
  // After "aaa bbb" the hyphen would make 8.
  const hyphenate = () => [6, 7];
  assert.deepEqual(set("aaa bbbbbb", { composer: "single-line", hyphenate, hyphenation: { enabled: true, minWord: 1, minBefore: 1, minAfter: 1 } }), ["aaa bb-", "bbbb"]);
});

test("indents come off each line's span, the first line's indent off the first line's; ctx.style has them", () => {
  const seen = [];
  registry["indents"] = { id: "indents", styleRuns(runs, ctx) { seen.push(ctx.style.indents); } };
  const text = "aaa bbb ccc ddd eee fff";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer, indents: { left: 10, right: 5, firstLine: 20 }, modifiers: ["indents"] });
    assert.deepEqual(lines.map((l) => [l.span.x0, l.span.x1]), [[30, 95], [10, 95], [10, 95]], composer);
    assert.equal(lines[0].items[0].x, 30, composer);
  }
  assert.deepEqual(seen.at(-1), { left: 10, right: 5, firstLine: 20, lastLineRight: 0 });
  // A negative first line indent hangs the first line out.
  const hanging = setLines(text, { indents: { left: 20, firstLine: -20 } });
  assert.deepEqual(hanging.map((l) => l.span.x0), [0, 20, 20]);
});

test("space before and after: between two paragraphs, the first's after and the second's before; none at the story's start", () => {
  const style = (more = {}) => ({ font, fontSize: 10, leading: 12, modifiers: [], ...more });
  const paragraphs = [
    { text: "aaa", style: style({ spaceBefore: 30, spaceAfter: 4 }) },
    { text: "bbb", style: style({ spaceBefore: 6 }) },
    { text: "ccc ddd eee fff", style: style() },
    { text: "ggg", style: style({ spaceBefore: -5, spaceAfter: Number.NaN }) },
  ];
  for (const composer of ["single-line", "paragraph"]) {
    const cache = {};
    const set = () => compose({ paragraphs: paragraphs.map((p) => ({ ...p, style: { ...p.style, composer } })) }, createFrame(0, 0, 100, 1000),
      { shape: shapeWith(), modifiers: registry, cache, checkFast: true }).lines;
    // The first at its ascent, as without; 4 + 6 more than a leading before the second; a
    // negative or missing space is none.
    const expected = [8, 8 + 12 + 10, 30 + 12, 42 + 12, 54 + 12];
    assert.deepEqual(set().map((l) => l.baseline), expected, composer);
    // Composed again, from the cache: the same.
    assert.deepEqual(set().map((l) => l.baseline), expected, composer);
  }
});

test("keep options: lines that would break a kept paragraph go on past the frame, as if to the next one", () => {
  // Each line 12 apart, the first at 8, 2 deep: in a frame h tall, the lines whose bottoms fit.
  const style = (more = {}) => ({ font, fontSize: 10, leading: 12, modifiers: [], ...more });
  const setIn = (height, styles, cache) => compose({ paragraphs: [
    { text: "aaa", style: style(styles[0]) },
    { text: "bbb ccc ddd eee fff ggg hhh", style: style(styles[1]) }, // three lines: 3, 3 and 1 words
    { text: "iii", style: style(styles[2]) },
  ] }, createFrame(0, 0, 100, height), { shape: shapeWith(), modifiers: registry, cache }).lines;
  const where = (lines) => lines.map((line) => [line.baseline, Boolean(line.meta.overset)]);
  // Without: four lines in a frame 50 tall, the fifth past it.
  assert.deepEqual(where(setIn(50, [])), [[8, false], [20, false], [32, false], [44, false], [56, true]]);
  // Kept with the next paragraph's first line: its last line goes too, its top at the frame's bottom (50).
  assert.deepEqual(where(setIn(50, [{}, { keepWithNext: 1 }])), [[8, false], [20, false], [32, false], [58, true], [70, true]]);
  // And its last two lines together: two go.
  assert.deepEqual(where(setIn(50, [{}, { keepWithNext: 1, keepLines: { start: 1, end: 2 } }])), [[8, false], [20, false], [58, true], [70, true], [82, true]]);
  // Broken inside it, all its lines kept together: all of it goes.
  assert.deepEqual(where(setIn(38, [{}, { keepLines: "all" }])), [[8, false], [46, true], [58, true], [70, true], [82, true]]);
  // Two lines at its start: one left before the frame's end isn't enough.
  assert.deepEqual(where(setIn(26, [{}, { keepLines: { start: 2, end: 1 } }])).map(([, overset]) => overset), [false, true, true, true, true]);
  // Kept with two lines of the next, where all would go: they break where they fall.
  assert.deepEqual(where(setIn(26, [{ keepWithNext: 2 }])), where(setIn(26, [])));
  // The same composed again, from the cache: not moved twice.
  const cache = {};
  const first = where(setIn(50, [{}, { keepWithNext: 1 }], cache));
  assert.deepEqual(where(setIn(50, [{}, { keepWithNext: 1 }], cache)), first);
  // Nothing past the frame: nothing moves.
  assert.deepEqual(where(setIn(1000, [{ keepWithNext: 5 }, { keepLines: "all" }])).map(([, overset]) => overset), [false, false, false, false, false]);
});

test("last line right indent: the paragraph's last line's span narrower on the right, justified there with Last line too", () => {
  // Each word 30, a space 5: two words a line at 100, three at 120.
  const text = "aaa bbb ccc ddd eee fff";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer, indents: { right: 5, lastLineRight: 20 }, modifiers: [{ id: "justify", params: { lastLine: true } }] });
    assert.deepEqual(lines.map((l) => [l.span.x0, l.span.x1]), [[0, 95], [0, 95], [0, 75]], composer);
    const last = lines.at(-1).items.at(-1);
    assert.equal(last.x + last.width, 75, composer);
    // A last line that doesn't fit the narrower span leaves a word for one more line.
    const narrower = setLines("aaa bbb ccc", { composer, width: 70, indents: { lastLineRight: 10 } });
    assert.deepEqual(narrower.map((l) => lineText("aaa bbb ccc", l)), ["aaa bbb", "ccc"], composer);
  }
  // Right to left, the frame's right is the line's start.
  const rtl = setLines("ابت ثجح خدذ رزس شصض", { direction: "rtl", indents: { lastLineRight: 30 } });
  assert.deepEqual([rtl.at(-1).span.x0, rtl.at(-1).span.x1], [0, 70]);
});

test("hanging indent: the lines after the first n indented at the start, or the first n at the end", () => {
  // Each word 30, a space 5.
  const text = "aaa bbb ccc ddd eee fff ggg";
  for (const composer of ["single-line", "paragraph"]) {
    const spans = (params) => setLines(text, { composer, modifiers: [{ id: "hanging-indent", params }] }).map((l) => [l.span.x0, l.span.x1]).slice(0, 3);
    assert.deepEqual(spans({ indent: 18, after: 1 }), [[0, 100], [18, 100], [18, 100]], composer);
    assert.deepEqual(spans({ indent: -30, after: -2 }), [[0, 70], [0, 70], [0, 100]], composer);
    assert.deepEqual(spans({ indent: 18, after: 2 }), [[0, 100], [0, 100], [18, 100]], composer);
  }
});

test("paragraph shape: each line's width from the list, the last repeating, where the position puts it", () => {
  const text = "aaa bbb ccc ddd eee fff ggg hhh";
  for (const composer of ["single-line", "paragraph"]) {
    const spans = (params) => setLines(text, { composer, modifiers: [{ id: "paragraph-shape", params }] }).map((l) => [l.span.x0, l.span.x1]);
    assert.deepEqual(spans({ widths: "100%, 70%, 40", position: "center" }), [[0, 100], [15, 85], [30, 70], [30, 70], [30, 70]], composer);
    assert.deepEqual(spans({ widths: "70%", position: "end" }).slice(0, 2), [[30, 100], [30, 100]], composer);
    // Not wider than the span; what isn't a width is left out.
    assert.deepEqual(spans({ widths: "200, x, 75%", position: "start" }).slice(0, 2), [[0, 100], [0, 75]], composer);
  }
});

test("balance ragged lines: lines about as long as each other, the last too; full lines left as they are", () => {
  const set = (text, modifiers) => setLines(text, { composer: "paragraph", modifiers }).map((l) => lineText(text, l));
  const text = "aa bbb cc dddd ee fff gg";
  assert.deepEqual(set(text, []), ["aa bbb cc", "dddd ee fff", "gg"]);
  assert.deepEqual(set(text, ["balance-ragged-lines"]), ["aa bbb", "cc dddd", "ee fff gg"]);
  const full = "aaa bbb ccc ddd eee fff";
  assert.deepEqual(set(full, ["balance-ragged-lines"]), ["aaa bbb ccc", "ddd eee fff"]);
  assert.deepEqual(set("aaa bbb", ["balance-ragged-lines"]), ["aaa bbb"]);
});

test("bind patterns: no break after an abbreviation or an initial, before a unit or a lone dash", () => {
  const set = (text, modifiers) => setLines(text, { modifiers }).map((l) => lineText(text, l));
  for (const [text, free, bound] of [
    ["aaaaa Mr. Smith", ["aaaaa Mr.", "Smith"], ["aaaaa", "Mr. Smith"]],
    ["aaaaa J. Smith", ["aaaaa J.", "Smith"], ["aaaaa", "J. Smith"]],
    ["aaaaaaa 10 kg", ["aaaaaaa 10", "kg"], ["aaaaaaa", "10 kg"]],
    ["aaaaaaa bb — cc", ["aaaaaaa bb", "— cc"], ["aaaaaaa", "bb — cc"]],
  ]) {
    assert.deepEqual(set(text, []), free, text);
    assert.deepEqual(set(text, ["bind-patterns"]), bound, text);
  }
  // Not a unit, nor an abbreviation: as without it.
  assert.deepEqual(set("aaaaaaa 10 kgs", ["bind-patterns"]), ["aaaaaaa 10", "kgs"]);
  assert.deepEqual(set("aaaaa Mrs Smith", ["bind-patterns"]), ["aaaaa Mrs", "Smith"]);
  // A pattern that isn't one binds nothing; a lower penalty only discourages.
  assert.deepEqual(set("aaaaa Mr. Smith", [{ id: "bind-patterns", params: { before: "(", after: "" } }]), ["aaaaa Mr.", "Smith"]);
});

test("french punctuation spacing: a thin space before ; ! ?, a word space before : and inside « », fixed and not broken", () => {
  // Each letter 10, a space 5. How wide the space at text[at] is set.
  const gap = (text, line, at) => {
    const before = line.items.find((item) => item.char === at - 1);
    const after = line.items.find((item) => item.char === at + 1);
    return after.x - (before.x + before.width);
  };
  for (const composer of ["single-line", "paragraph"]) {
    const set = (text, modifiers) => setLines(text, { composer, modifiers }).map((l) => lineText(text, l));
    // No break before the punctuation, nor after «.
    assert.deepEqual(set("aaaaaaa bb ?", []), ["aaaaaaa bb", "?"], composer);
    assert.deepEqual(set("aaaaaaa bb ?", ["french-spacing"]), ["aaaaaaa", "bb ?"], composer);
    assert.deepEqual(set("aaaaaaaa « b", ["french-spacing"]), ["aaaaaaaa", "« b"], composer);
    // Justified, the thin space keeps its width while the word spaces stretch.
    const text = "aa bb ? cc dd ee";
    const plain = setLines(text, { composer, modifiers: ["justify"] });
    const french = setLines(text, { composer, modifiers: ["french-spacing", "justify"] });
    assert.deepEqual(french.map((l) => lineText(text, l)), ["aa bb ? cc", "dd ee"], composer);
    assert.ok(gap(text, plain[0], 5) > 5, composer);
    assert.ok(Math.abs(gap(text, french[0], 5) - 2.5) < 1e-6, composer);
    assert.ok(gap(text, french[0], 2) > 5, composer);
    // After Justify in the stack too.
    const after = setLines(text, { composer, modifiers: ["justify", "french-spacing"] });
    assert.ok(Math.abs(gap(text, after[0], 5) - 2.5) < 1e-6, composer);
    // A word space before : and inside « », also fixed.
    const quoted = "« aa » : bb cc dd";
    const lines = setLines(quoted, { composer, modifiers: ["french-spacing", "justify"] });
    assert.deepEqual(lines.map((l) => lineText(quoted, l)), ["« aa » : bb", "cc dd"], composer);
    for (const at of [1, 4, 6]) assert.ok(Math.abs(gap(quoted, lines[0], at) - 5) < 1e-6, `${composer} ${at}`);
    assert.ok(gap(quoted, lines[0], 8) > 5, composer);
    // Guillemets off: those are word spaces again.
    const off = setLines(quoted, { composer, modifiers: [{ id: "french-spacing", params: { guillemets: false } }, "justify"] });
    assert.ok(gap(quoted, off[0], 1) > 5, composer);
  }
});

test("french punctuation spacing adds the spaces where none is typed, unless Add missing spaces is off", () => {
  // Each letter 10, a space 5. Where each character starts on the line.
  const xs = (text, modifiers) => {
    const [line] = setLines(text, { width: 300, modifiers });
    return Object.fromEntries(line.items.map((item) => [item.char, item.x]));
  };
  // Vraiment?! «Oui»: thin before ?, nothing between ? and !, a word space
  // inside the guillemets.
  const text = "aa?! «b» c:d e:";
  const plain = xs(text, []);
  const french = xs(text, ["french-spacing"]);
  assert.equal(french[2] - plain[2], 2.5); // before ?
  assert.equal(french[3] - french[2], 10); // ? and ! together
  assert.equal(french[6] - french[5], 15); // after «
  assert.equal(french[7] - french[6], 15); // before »
  assert.equal(french[10] - french[9], 10); // not inside c:d
  assert.equal(french[11] - french[10], 10);
  assert.equal(french[14] - french[13], 15); // before a : that ends a word
  assert.deepEqual(xs(text, [{ id: "french-spacing", params: { missing: false } }]), plain);
  // Justified, the added space stays as it is while the word spaces stretch.
  const justified = "aa bb? cc dd";
  const [line] = setLines(justified, { width: 80, modifiers: ["french-spacing", "justify"] });
  const at = Object.fromEntries(line.items.map((item) => [item.char, item.x]));
  assert.equal(at[5] - at[4], 12.5);
  assert.ok(at[3] - at[1] > 15);
});

test("the gaps hook: an empty gap before each character it names, for glue to widen", () => {
  const seen = [];
  registry["gaps-at"] = {
    id: "gaps-at",
    gaps: (ctx) => [2, 4, 99, "x"],
    glue(space) {
      if (space.kind !== "gap") return;
      seen.push([space.char, space.unit, space.natural]);
      space.natural = 3;
    },
  };
  // Not inside a ligature, nor beside a space.
  const text = "abc d";
  const [line] = setLines(text, { shape: shapeWith(new Set([1])), modifiers: ["gaps-at"] });
  assert.ok(seen.length > 0);
  for (const glued of seen) assert.deepEqual(glued, [2, 5, 0]);
  assert.deepEqual(line.items.map((item) => item.x), [0, 23, 33, 38]);
});

test("spacing patterns: thin spaces in initials, dates, digit groups and before units, hair spaces at an em dash", () => {
  // Each letter 10, a space 5. How much wider than its glyph each character's gap after is.
  const extra = (text, modifiers) => {
    const [line] = setLines(text, { width: 1000, modifiers });
    const x = Object.fromEntries(line.items.map((item) => [item.char, item.x + item.width]));
    return (at) => line.items.find((item) => item.char === at).x - x[at - 1];
  };
  const text = "M.A. 25.3.2023 100% 12345 1234 a—b 3x4";
  const plain = extra(text, []);
  const spaced = extra(text, ["spacing-patterns"]);
  const at = (s, from = 0) => text.indexOf(s, from);
  for (const [where, width] of [
    [at("A"), 2.5], [at("3."), 2.5], [at("2023"), 2.5], [at("%"), 2.5], [at("345"), 2.5], [at("—"), 1], [at("b"), 1],
    [at("5."), 0], [at("023"), 0], [at("234 "), 0], [at("x"), 5],
  ]) {
    assert.equal(plain(where), 0, `${where}`);
    assert.equal(spaced(where), width, `${where}`);
  }
  // Four digits too; your own pattern.
  const more = extra(text, [{ id: "spacing-patterns", params: { digits: "4", pattern: "(?<=\\d)\\s*(?=x\\d)" } }]);
  assert.equal(more(at("234 ")), 2.5);
  assert.equal(more(at("x")), 2.5);
  // Math signs and ratios: both sides alike, between numbers; not a sign,
  // 10× better, hex, nor a time.
  const math = "3x4 1−1=2 5×cm 1:1 3:00 +12 10× 0x1F 16:9";
  const signs = extra(math, ["spacing-patterns"]);
  const thin = extra(math, [{ id: "spacing-patterns", params: { math: "thin" } }]);
  const on = (s, offset = 0) => math.indexOf(s) + offset;
  for (const where of [on("x4"), on("x4", 1), on("−"), on("−", 1), on("=2"), on("=2", 1)]) {
    assert.equal(signs(where), 5, `${where}`);
    assert.equal(thin(where), 2.5, `${where}`);
  }
  for (const where of [on(":1 "), on(":1 ", 1), on(":9"), on(":9", 1)]) assert.equal(signs(where), 2.5, `${where}`);
  for (const where of [on("×c"), on("×c", 1), on(":00"), on(":00", 1), on("12"), on("× "), on("x1F"), on("x1F", 1)]) {
    assert.equal(signs(where), 0, `${where}`);
  }
  // Off: nothing.
  const off = extra(text, [{ id: "spacing-patterns", params: { initials: false, dates: false, digits: "off", units: false, dashes: false } }]);
  for (const where of [at("A"), at("3."), at("%"), at("345"), at("—")]) assert.equal(off(where), 0, `${where}`);
  // Typed: M. A., 1 000, 10 %: thin, fixed in a justified line, not broken.
  const typed = "M. A. 1 000 kg aa bb";
  const [line] = setLines(typed, { width: 120, modifiers: ["spacing-patterns", "justify"] });
  const x = Object.fromEntries(line.items.map((item) => [item.char, item]));
  const gap = (a) => x[a + 1].x - (x[a - 1].x + x[a - 1].width);
  for (const space of [2, 7, 11]) assert.equal(gap(space), 2.5, `${space}`);
  assert.ok(gap(5) > 5);
  for (const composer of ["single-line", "paragraph"]) {
    const set = (t, modifiers) => setLines(t, { composer, modifiers }).map((l) => lineText(t, l));
    assert.deepEqual(set("aaaaaaa 10 %", []), ["aaaaaaa 10", "%"], composer);
    assert.deepEqual(set("aaaaaaa 10 %", ["spacing-patterns"]), ["aaaaaaa", "10 %"], composer);
    // After an em dash a line may break; before it, not.
    assert.deepEqual(set("aaaaaa bb — cccc", ["spacing-patterns"]), ["aaaaaa bb —", "cccc"], composer);
    // – – stays together, a suffix with the word before it; their spaces as they are.
    assert.deepEqual(set("aaaaaaa b – – cc", []), ["aaaaaaa b –", "– cc"], composer);
    assert.deepEqual(set("aaaaaaa b – – cc", ["spacing-patterns"]), ["aaaaaaa b", "– – cc"], composer);
    assert.deepEqual(set("aaaaaaa bb -cc", []), ["aaaaaaa bb", "-cc"], composer);
    assert.deepEqual(set("aaaaaaa bb -cc", ["spacing-patterns"]), ["aaaaaaa", "bb -cc"], composer);
  }
});

test("OpenType features: the paragraph's, then a run's and a modifier's, reach the shaper", () => {
  // Which features each character was shaped with.
  const seen = new Map();
  const base = shapeWith();
  const shape = (segment, variations) => {
    const items = base(segment, variations);
    for (const item of items) seen.set(segment.context.start + item.char, segment.features.filter((f) => f !== "chws").join(" "));
    return items;
  };
  registry["small-caps-b"] = {
    id: "small-caps-b",
    styleRuns: (runs, ctx) => runs.flatMap((run) => (run.start <= 4 && run.end >= 7
      ? [{ ...run, end: 4 }, { ...run, start: 4, end: 7, features: [...run.features, "smcp", "-onum"] }, { ...run, start: 7 }]
      : [run])),
  };
  const text = "aaa bbb ccc";
  setLines(text, { shape, features: ["onum", "bogus!", "liga"], modifiers: ["small-caps-b"] });
  assert.equal(seen.get(0), "onum liga");
  assert.equal(seen.get(5), "liga smcp -onum");
  assert.equal(seen.get(9), "onum liga");
});

test("opentype patterns: small caps for capitals and units, superscript footnotes, subscripts and fractions", () => {
  const spans = (text, params = {}) => {
    const runs = registry["opentype-patterns"].styleRuns([{ start: 0, end: text.length, features: [] }], { text }, {
      ...Object.fromEntries(Object.entries(registry["opentype-patterns"].params).map(([key, spec]) => [key, spec.default])), ...params,
    });
    return runs.filter((run) => run.features.length > 0).map((run) => `${text.slice(run.start, run.end)}:${run.features.join("+")}`);
  };
  assert.deepEqual(spans("MTV:llä ja MF DOOMin, IJssel, MP3, CO2"), ["MTV:c2sc", "MF:c2sc", "DOOM:c2sc"]);
  assert.deepEqual(spans("kello 3:00 am, +120 °C, 2,59 €/min, $5"), ["am:smcp+c2sc", "C:smcp+c2sc", "€:smcp+c2sc", "$:smcp+c2sc"]);
  assert.deepEqual(spans("elää).1 Ja fact.’”2 vaan 1,5 ja 25.3.2023 ja 3:00"), ["1:sups", "2:sups"]);
  assert.deepEqual(spans("B12 ja H2O, 1/2 tai 24/7", { subscripts: true, fractions: true }), ["12:subs", "2:subs", "1/2:frac", "24/7:frac"]);
  assert.deepEqual(spans("B12 ja 1/2"), []);
  assert.deepEqual(spans("aa Bb cc", { capitals: false, pattern: "\\bB\\w", features: "smcp, onum" }), ["Bb:smcp+onum"]);
  assert.deepEqual(spans("aa Bb", { capitals: false, pattern: "(" }), []);
});

test("ctx.startChar is where the line starts in the text, in every line's hooks", () => {
  const seen = [];
  registry["start-char"] = {
    id: "start-char",
    lineSpan(span, items, ctx) { seen.push(["lineSpan", ctx.startChar, items[0].char]); },
    lineEnd(line, ctx) { seen.push(["lineEnd", ctx.startChar, line.items[0].char]); },
    placeLine(line, ctx) { line.meta.startChar = ctx.startChar; },
    paragraphEnd(lines, ctx) { seen.push(["paragraphEnd", ctx.startChar, lines.at(-1).items[0].char]); },
  };
  const text = "aaaa bbbbbbbbbb";
  for (const composer of ["single-line", "paragraph"]) {
    seen.length = 0;
    const lines = setLines(text, { composer, hyphenate: () => [10], hyphenation: { enabled: true }, modifiers: ["start-char"] });
    assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaaa bbbbb-", "bbbbb"], composer);
    assert.deepEqual(lines.map((l) => l.meta.startChar), [0, 10], composer);
    assert.ok(seen.length > 4, composer);
    for (const [hook, startChar, first] of seen) assert.equal(startChar, first, `${composer} ${hook}`);
  }
});

// Each word 20 and a space 5, which goes from 2.5 to 10 (min 0.5, max 2).
const roomy = { composer: "paragraph", modifiers: ["justify"], wordSpacing: { min: 0.5, desired: 1, max: 2 } };
const roomier = { ...roomy, wordSpacing: { min: 0.5, desired: 1, max: 3 } };

test("looseness: the paragraph a line longer or shorter if it can be, else the nearest count", () => {
  const text = "aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo";
  const count = (options) => setLines(text, { ...roomier, width: 112, tolerance: 10000, ...options }).length;
  assert.equal(count({}), 4);
  assert.equal(count({ composerSettings: { looseness: 1 } }), 5);
  assert.equal(count({ composerSettings: { looseness: -1 } }), 3);
  // Five is as many as it can take at this tolerance.
  assert.equal(count({ composerSettings: { looseness: 5 } }), 5);
  // With no room for a line more, it stays as it is.
  const tight = setLines(text, { ...roomier, width: 112, tolerance: 100, composerSettings: { looseness: 1 } });
  assert.equal(tight.length, 4);
  // The single-line composer ignores it.
  assert.equal(count({ composer: "single-line", composerSettings: { looseness: 1 } }), count({ composer: "single-line" }));
});

test("emergency stretch: a paragraph with a line past tolerance shares the badness out, set with the stretch it has", () => {
  const text = "a bbbb ccc dd eee fffff ggggg";
  const options = { ...roomy, width: 85, tolerance: 100 };
  const without = setLines(text, options);
  const lines = setLines(text, { ...options, composerSettings: { emergencyStretch: 30 } });
  assert.deepEqual(without.map((l) => lineText(text, l)), ["a bbbb ccc", "dd eee", "fffff", "ggggg"]);
  assert.deepEqual(lines.map((l) => lineText(text, l)), ["a bbbb", "ccc dd", "eee fffff", "ggggg"]);
  const worst = (ls) => Math.max(...ls.map((l) => l.cost));
  assert.ok(worst(lines) < 100 && worst(without) > 10000, `${worst(lines)}, ${worst(without)}`);
  assert.ok(lines.every((l) => l.meta.emergencyStretch === 30));
  // Each line placed as it is on its own, where nothing needs the extra.
  for (const line of lines.slice(0, -1)) {
    const alone = setLines(lineText(text, line), { ...options, modifiers: [{ id: "justify", params: { lastLine: true } }] });
    assert.equal(alone.length, 1);
    // (Less the space it ends with.)
    assert.deepEqual(line.items.slice(0, -1).map((i) => i.x), alone[0].items.map((i) => i.x), lineText(text, line));
  }
  // Without a line past tolerance, there's no second pass.
  const fine = setLines(text, { ...options, tolerance: 10000000, composerSettings: { emergencyStretch: 30 } });
  assert.ok(fine.every((l) => l.meta.emergencyStretch === undefined));
});

test("demerits: with adjacent demerits 0, a loose line may follow a tight one", () => {
  const text = "aaa bbbb cc dddd e f g hh iiii";
  const options = { ...roomy, width: 80, tolerance: 10000 };
  const fitness = (lines) => lines.map((l) => l.fitness);
  const usual = setLines(text, options);
  assert.deepEqual(usual.map((l) => lineText(text, l)), ["aaa bbbb", "cc dddd", "e f g hh", "iiii"]);
  assert.deepEqual(fitness(usual), [3, 3, 3, 1]);
  const lines = setLines(text, { ...options, composerSettings: { demerits: { adjacent: 0 } } });
  assert.deepEqual(lines.map((l) => lineText(text, l)), ["aaa bbbb", "cc dddd e", "f g hh", "iiii"]);
  assert.deepEqual(fitness(lines), [3, 1, 3, 1]);
  // Less badness, which is what the 10000 for each jump outweighs.
  assert.ok(demerits(lines) - 20000 < demerits(usual) && demerits(usual) < demerits(lines));
});

test("the composerSettings hook: the first in the stack wins, and without it the style's apply", () => {
  const text = "aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo";
  const count = (options) => setLines(text, { ...roomier, width: 112, tolerance: 10000, ...options }).length;
  const settings = (looseness) => ({ id: "composer-settings", params: { looseness } });
  assert.equal(count({ modifiers: ["justify", settings(1), settings(-1)] }), 5);
  assert.equal(count({ modifiers: ["justify", settings(-1), settings(1)] }), 3);
  // The modifier's over the style's.
  assert.equal(count({ modifiers: ["justify", settings(1)], composerSettings: { looseness: -1 } }), 5);
  assert.equal(count({ modifiers: ["justify"], composerSettings: { looseness: -1 } }), 3);
});

test("single word justification: a justified line of one word at the start, center or end, or its letters spread", () => {
  // "aaaaa" is 50 wide at 100, a line to itself; "ccc dd" is the last line.
  const text = "aaaaa bbbbbbbbb ccc dd";
  const xs = (line) => line.items.filter((i) => !i.isSpace).map((i) => i.x);
  for (const modifier of ["justify", "tex-justify", "semi-justify", "alternate-justified-rag"]) {
    for (const composer of ["single-line", "paragraph"]) {
      const set = (singleWord, options) => setLines(text, { composer, singleWord, modifiers: [modifier], ...options });
      const label = `${modifier} ${composer}`;
      assert.deepEqual(set(undefined).map((l) => lineText(text, l)), ["aaaaa", "bbbbbbbbb", "ccc dd"], label);
      assert.deepEqual(xs(set(undefined)[0]), [0, 10, 20, 30, 40], label);
      assert.deepEqual(xs(set("start")[0]), [0, 10, 20, 30, 40], label);
      assert.deepEqual(xs(set("center")[0]), [25, 35, 45, 55, 65], label);
      assert.deepEqual(xs(set("end")[0]), [50, 60, 70, 80, 90], label);
      // Full: the four gaps take the 50 equally; past the letter spacing's
      // maximum, as bad as 10000 and more as it goes further.
      const full = set("full");
      assert.deepEqual(xs(full[0]), [0, 22.5, 45, 67.5, 90], label);
      assert.ok(full[0].cost > 10000 && full[0].cost < 20000, `${label}: ${full[0].cost}`);
      // Lines with a word space and the last line are as they were.
      assert.deepEqual(xs(full[2]), xs(set("start")[2]), label);
      // With letter spacing that can stretch, as far past that.
      const letterSpacing = { min: 0, desired: 0, max: 0.5 };
      assert.deepEqual(xs(set("full", { letterSpacing })[0]), [0, 22.5, 45, 67.5, 90], label);
    }
  }
  // A justified line with word spaces keeps its letters, even with letter
  // spacing that may stretch.
  const spaced = setLines("aaaa bbbb cccccccc", { singleWord: "full", modifiers: ["justify"], letterSpacing: { min: 0, desired: 0, max: 0.1 } });
  assert.deepEqual(spaced.map((l) => lineText("aaaa bbbb cccccccc", l)), ["aaaa bbbb", "cccccccc"]);
  const line = spaced[0];
  assert.equal(line.items.at(-2).x + line.items.at(-2).width, 100);
  assert.ok(line.meta.wordSpace > 1);
  // The last line, with Last line too, is set as the others.
  const last = setLines("aaaaa", { singleWord: "center", modifiers: [{ id: "justify", params: { lastLine: true } }] });
  assert.deepEqual(xs(last[0]), [25, 35, 45, 55, 65]);
  assert.deepEqual(xs(setLines("aaaaa", { singleWord: "center", modifiers: ["justify"] })[0]), [0, 10, 20, 30, 40]);
});

// TeX's demerits for a paragraph's lines, as the paragraph composer counts
// them.
function demerits(lines) {
  let total = 0;
  let fitness = 1;
  let hyphens = 0;
  for (const line of lines) {
    total += (10 + line.cost) ** 2 + Math.sign(line.penalty) * line.penalty ** 2;
    if (line.break === "hyphen" && hyphens > 0) total += 10000;
    if (line.break === "end" && hyphens > 0) total += 5000;
    if (Math.abs(line.fitness - fitness) > 1) total += 10000;
    fitness = line.fitness;
    hyphens = line.break === "hyphen" ? hyphens + 1 : 0;
  }
  return total;
}

// A small seeded random number generator, so the texts are the same each run.
function random(seed) {
  return () => {
    seed = (seed * 1664525 + 1013904223) % 4294967296;
    return seed / 4294967296;
  };
}

test("the paragraph composer never does worse than the single-line composer", () => {
  const next = random(7);
  for (let round = 0; round < 40; round++) {
    const words = Array.from({ length: 30 }, () => "x".repeat(1 + Math.floor(next() * 9)));
    const text = words.join(" ");
    const width = 80 + Math.floor(next() * 120);
    for (const modifiers of [["justify"], ["tex-justify"], ["semi-justify"], []]) {
      const options = { width, modifiers };
      const single = demerits(setLines(text, { ...options, composer: "single-line" }));
      const paragraph = demerits(setLines(text, { ...options, composer: "paragraph" }));
      assert.ok(paragraph <= single + 1e-6, `${modifiers} at ${width}: ${paragraph} > ${single}`);
    }
  }
});

test("semi-justify: no ragged line with room for the next word, on either composer", () => {
  // The paragraph composer once cut lines short, leaving them ragged, so that
  // fewer lines were ragged: one ragged line costs as much as any other.
  const next = random(11);
  for (let round = 0; round < 40; round++) {
    const words = Array.from({ length: 40 }, () => "x".repeat(1 + Math.floor(next() * 9)));
    const text = words.join(" ");
    const width = 80 + Math.floor(next() * 120);
    for (const composer of ["single-line", "paragraph"]) {
      const lines = setLines(text, { width, modifiers: ["semi-justify"], composer });
      lines.forEach((line, n) => {
        if (!line.meta.dropped || line.break === "end") return;
        const visible = line.items.filter((item) => !item.isSpace);
        const gap = line.span.x1 - (visible.at(-1).x + visible.at(-1).width);
        let word = 0;
        for (const item of lines[n + 1].items) {
          if (item.isSpace) break;
          word += item.width;
        }
        assert.ok(word + 5 * 0.8 > gap, `${composer} at ${width}: line ${n} has ${gap} left, the next word ${word}`);
      });
    }
  }
});

test("the paragraph composer keeps line state in order (mesostic)", () => {
  const text = "a clever cat ate all the lovely little lemons, my friend said, and then I went home with milk and a small meal while she made tea";
  const lines = setLines(text, { width: 120, modifiers: ["mesostic"], composer: "paragraph" });
  const anchored = lines.flatMap((line) => line.pins
    .filter((pin) => pin.at === "item")
    .map((pin) => text[line.items[pin.item].char].toLowerCase()));
  // Each anchored line moves one character along "Call me Ishmael": c, a, l,
  // l, then a space (not an item pin), m, e, ...
  const expected = [..."callmeishmael"];
  assert.deepEqual(anchored, expected.slice(0, anchored.length));
  assert.ok(anchored.length >= 5, `only ${anchored.join("")}`);
});

test("justify stretches spaces past their limit only until that's as bad as giving up", () => {
  const word = "x".repeat(12); // with the eight words before it, too wide for a line
  const set = (text, width, composer) => setLines(text, { width, composer, modifiers: ["justify"] });
  for (const composer of ["single-line", "paragraph"]) {
    // Seven spaces stretched about 10 times their stretch: still justified.
    const loose = set(`aa bb cc dd ee ff gg hh ${word}`, 310, composer)[0];
    assert.equal(loose.meta?.dropped, undefined, composer);
    assert.ok(Math.abs(loose.items.at(-2).x + loose.items.at(-2).width - 310) < 0.01, composer);
    // One space across most of the line: left ragged, as one word would be,
    // so the line holds both words rather than one.
    const text = `aa bb ${word}${word}`;
    const [two] = set(text, 200, composer);
    assert.equal(lineText(text, two), "aa bb", composer);
    assert.equal(two.meta?.dropped, "start, end", composer);
    assert.ok(two.items.at(-1).x < 60, composer);
  }
});

test("mesostic: a line without its letter is set as one, not as single words", () => {
  // The "a" of "Call" isn't reachable from "mind": the words up to it go on one line, on the axis.
  const text = "Call me Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse";
  const lines = setLines(text, { width: 320, modifiers: ["justify", { id: "mesostic", params: { position: 31 } }], composer: "paragraph" });
  const words = lines.map((line) => lineText(text, line).split(" ").length);
  assert.ok(words.every((count, k) => count > 1 || k === lines.length - 1), lines.map((line) => lineText(text, line)).join(" / "));
});

// A font with a width axis: at wdth w, letters are w / 10 wide (10 at 100).
const variable = { ...font, axes: { wdth: { min: 50, default: 100, max: 150 } } };
function variableShape({ text }, variations) {
  const wdth = variations?.wdth ?? 100;
  return [...text].map((char, k) => ({
    kind: "glyph", gid: char.charCodeAt(0), char: k, font: variable, size: 10,
    width: char === " " ? 5 : wdth / 10, ascent: 8, descent: 2, isSpace: char === " ", x: 0,
  }));
}

const lineEnd = (line) => {
  const last = line.items.findLast((item) => !item.isSpace);
  return last.x + (last.drawnWidth ?? last.width);
};

test("letter spacing is used only when word spaces are at their limit", () => {
  // "aaaa bbbb" is 85 wide; 100 needs 15. The space may stretch by 2.5 (to
  // 150%), letter spacing by 1 per gap (20% of a 5 wide space), 6 gaps.
  const text = "aaaa bbbb cc";
  const lines = setLines(text, {
    modifiers: ["justify"], wordSpacing: { min: 1, desired: 1, max: 1.5 },
    letterSpacing: { min: 0, desired: 0, max: 0.2 },
  });
  const first = lines[0];
  assert.equal(lineText(text, first), "aaaa bbbb");
  near(lineEnd(first), 100);
  // Letters take their full 6 × 1; the space the other 9 (overstretching past 2.5).
  near(first.meta.letterSpace, 0.2);
  near(first.meta.wordSpace, (5 + 9) / 5);
});

test("glyph scaling stretches glyphs, after word spaces and letter spacing", () => {
  const text = "aaaa bbbb cc";
  const lines = setLines(text, {
    modifiers: ["semi-justify"], wordSpacing: { min: 1, desired: 1, max: 1.5 },
    glyphScaling: { min: 1, desired: 1, max: 1.2 },
  });
  const first = lines[0];
  near(lineEnd(first), 100);
  // The space takes 2.5, the 8 glyphs (80 wide) the other 12.5: 15.6%.
  near(first.meta.glyphScale, 1 + 12.5 / 80);
  assert.ok(first.items.filter((item) => !item.isSpace).every((item) => Math.abs(item.scaleX - (1 + 12.5 / 80)) < 1e-6));
});

// naturalCenters as it was before eachNaturalCenter, to check that against.
function naturalCentersByMaps(line) {
  const { items, expansions } = line;
  const byAfter = new Map();
  expansions.forEach((e, i) => {
    if (!byAfter.has(e.after)) byAfter.set(e.after, []);
    byAfter.get(e.after).push(i);
  });
  for (const list of byAfter.values()) list.sort((a, b) => expansions[a].count - expansions[b].count);
  const inside = new Array(items.length).fill(-1);
  expansions.forEach((e, i) => { for (let j = 1; j <= e.count; j++) inside[e.after + j] = i; });
  const out = [];
  let x = 0;
  for (let k = -1; k < items.length; k++) {
    if (k >= 0 && inside[k] < 0) {
      if (!items[k].isSpace) out.push({ item: k, center: x + items[k].width / 2 });
      x += items[k].width;
    }
    for (const e of byAfter.get(k) ?? []) {
      const { kind, after, natural } = expansions[e];
      if (kind === "glyph") out.push({ item: after + 1, center: x + natural / 2 });
      else out.push({ expansion: e, center: x + natural / 2 });
      x += natural;
    }
  }
  return out;
}

test("naturalCenters: every visible item and expansion in line order, with letter spacing, glyph scaling and a lead", () => {
  const seen = [];
  registry["centers"] = {
    id: "centers",
    lineStart: (ctx) => (ctx.lineIndex === 1 ? { text: "x", space: 7 } : null),
    lineEnd(line) { seen.push(line); return {}; },
  };
  const text = "aaaa  bbbb cc dd";
  for (const style of [{}, { letterSpacing: { min: -0.1, desired: 0.1, max: 0.2 }, glyphScaling: { min: 0.9, desired: 1.05, max: 1.1 } }]) {
    seen.length = 0;
    setLines(text, { width: 70, composer: "paragraph", modifiers: ["centers"], ...style });
    assert.ok(seen.length > 3);
    for (const line of seen) assert.deepEqual(naturalCenters(line), naturalCentersByMaps(line));
  }
});

test("lineStart text at the end: after the last visible item and a fixed space, before the spaces ending the line", () => {
  registry["tail"] = { id: "tail", lineStart: () => ({ text: "x", space: 7, at: "end" }) };
  const text = "aaaa bbbb cc dd";
  const lines = setLines(text, { width: 70, modifiers: ["tail"], letterSpacing: { min: -0.1, desired: 0.1, max: 0.2 } });
  assert.ok(lines.length > 1);
  for (const line of lines) {
    let end = line.items.length;
    while (line.items[end - 1].isSpace) end--;
    const mark = line.items[end - 1];
    assert.equal(mark.char, -1, "the mark is the last visible item");
    assert.equal(line.lead, 0);
    assert.equal(line.tail, 1);
    const before = line.items[end - 2];
    near(mark.x, before.x + before.width + 7);
    assert.ok(!line.expansions.some((e) => e.kind === "letter" && e.after === end - 2), "no letter spacing beside it");
    assert.ok(line.items.slice(end).every((item) => item.isSpace && item.char >= 0), "the line's own spaces after it");
  }
  delete registry["tail"];
});

test("the width axis widens glyphs before glyph scaling, at one value per line", () => {
  // At wdth 100 letters are 10 wide; up to 120 they reach 12, down to 80, 8.
  // "cccccc" doesn't fit on the first line even at 80.
  const text = "aaaa bbbb cccccc";
  const lines = setLines(text, {
    shape: variableShape, font: variable, modifiers: ["semi-justify"], wordSpacing: { min: 1, desired: 1, max: 1 },
    widthAxis: { enabled: true, min: 80, desired: 100, max: 120 },
    glyphScaling: { min: 1, desired: 1, max: 1.1 },
  });
  const first = lines[0];
  near(lineEnd(first), 100);
  // 15 over 8 glyphs: the axis gives up to 16, so wdth 100 + 15/16 × 20.
  near(first.meta.wdth, 100 + (15 / 16) * 20);
  assert.equal(first.meta.glyphScale, undefined);
  for (const item of first.items.filter((item) => !item.isSpace)) near(item.variations.wdth, first.meta.wdth);
});

test("the width axis is ignored for a font without one", () => {
  const text = "aaaa bbbb cc";
  const lines = setLines(text, { modifiers: ["justify"], widthAxis: { enabled: true, min: 80, desired: 100, max: 120 } });
  assert.equal(lines[0].meta.wdth, undefined);
});


// Text wrap. Lines are 12 apart; with ascent 8 the first band is 0..12.
const words = "aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo pp qq rr ss tt uu vv ww xx yy zz";

test("a frame's spans leave out a wrap object across the whole band", () => {
  const frame = createFrame(0, 0, 200, 100, { wraps: [{ points: rectangle(80, 20, 40, 30), offset: 5 }] });
  assert.deepEqual(frame.getSpans(0, 12), [{ x0: 0, x1: 200 }]);
  // The band 8..20 reaches the object's offset (from y 15).
  assert.deepEqual(frame.getSpans(8, 12), [{ x0: 0, x1: 75 }, { x0: 125, x1: 200 }]);
  assert.deepEqual(frame.getSpans(60, 12), [{ x0: 0, x1: 200 }]);
  const sides = (side) => createFrame(0, 0, 200, 100, { side, wraps: [{ points: rectangle(50, 20, 40, 30) }] }).getSpans(24, 12);
  assert.deepEqual(sides("largest"), [{ x0: 90, x1: 200 }]);
  assert.deepEqual(sides("left"), [{ x0: 0, x1: 50 }]);
  assert.deepEqual(sides("right"), [{ x0: 90, x1: 200 }]);
});

test("an ellipse narrows the span along its curve", () => {
  const frame = createFrame(0, 0, 200, 200, { wraps: [{ points: ellipse(100, 100, 50, 50) }] });
  const [left] = frame.getSpans(94, 12); // band through the middle
  assert.ok(Math.abs(left.x1 - 50) < 0.2);
  const [nearTop] = frame.getSpans(50, 6); // band 50..56, near the top
  assert.ok(nearTop.x1 > 70 && nearTop.x1 < 90);
});

test("with both sides, each span of a row is its own line, in reading order", () => {
  const lines = setLines(words, { width: 200, frame: { wraps: [{ points: rectangle(80, 14, 40, 30) }] } });
  const rows = new Map();
  for (const line of lines) {
    if (!rows.has(line.baseline)) rows.set(line.baseline, []);
    rows.get(line.baseline).push(line);
  }
  const [first, second, third] = [...rows.values()];
  assert.equal(first.length, 1);
  assert.equal(second.length, 2);
  assert.deepEqual(second.map((line) => [line.span.x0, line.span.x1]), [[0, 80], [120, 200]]);
  assert.equal(third.length, 2);
  // Reading order: the left line's text comes before the right line's.
  assert.ok(second[0].end <= second[1].start);
  for (const line of lines) {
    const last = line.items.findLast((item) => !item.isSpace);
    assert.ok(line.items[0].x >= line.span.x0 && last.x + last.width <= line.span.x1 + 1e-6);
  }
});

test("rows with only narrow spans are skipped", () => {
  // A wide object leaves 20 on each side: under 3 em (30), so the text jumps
  // below it.
  const lines = setLines(words, { width: 200, frame: { wraps: [{ points: rectangle(20, 14, 160, 30) }] } });
  for (const line of lines) assert.ok(line.span.x1 - line.span.x0 === 200);
  const baselines = [...new Set(lines.map((line) => line.baseline))];
  assert.deepEqual(baselines.slice(0, 3), [8, 56, 68]);
});

test("the paragraph composer fills the same slots as the single-line composer", () => {
  const options = { width: 200, modifiers: ["justify"], frame: { wraps: [{ points: ellipse(100, 40, 40, 30) }] } };
  const single = setLines(words, options);
  const paragraph = setLines(words, { ...options, composer: "paragraph" });
  const slots = (lines) => lines.map((line) => `${line.baseline} ${line.span.x0.toFixed(2)}`);
  const prefix = Math.min(single.length, paragraph.length);
  assert.deepEqual(slots(paragraph).slice(0, prefix), slots(single).slice(0, prefix));
});

test("the next paragraph starts in the next span of the same row", () => {
  const lines = setLines("aa bb\ncc dd", { width: 200, frame: { wraps: [{ points: rectangle(80, 0, 40, 30) }] } });
  assert.equal(lines.length, 2);
  assert.equal(lines[0].baseline, lines[1].baseline);
  assert.equal(lines[1].span.x0, 120);
});

// A stand-in shaper that follows the run's size: letters one size wide,
// spaces and hyphens half, ascent and descent from the font. At size 10 it
// is shapeWith()'s.
function sized({ text, style: { font: runFont, fontSize } }) {
  return [...text].map((char, k) => ({
    kind: "glyph", gid: 0, char: k, font: runFont, size: fontSize,
    width: char === " " || char === "-" ? fontSize / 2 : fontSize,
    ascent: runFont.ascender * fontSize, descent: -runFont.descender * fontSize, isSpace: char === " ", x: 0,
  }));
}

// One paragraph with runs, set by the sized shaper.
function setRuns(text, runs, { width = 100, frame: frameOptions, modifiers = [], hyphenate, ...style } = {}) {
  const paragraph = {
    text, runs,
    style: { font, fontSize: 10, leading: 12, modifiers: modifiers.map((m) => (typeof m === "string" ? { id: m, enabled: true, params: {} } : { enabled: true, params: {}, ...m })), ...style },
  };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, width, 1000, frameOptions),
    { checkFast: true, shape: sized, hyphenate, modifiers: registry }).lines;
}

const big = (start, end, more = {}) => ({ start, end, fontSize: 20, leading: 24, ...more });

// An anchored object's character, and a paragraph's objects at one size.
const OBJECT = "\uFFFC";
const objectsIn = (text, width, height) => [...text.matchAll(/\uFFFC/g)].map((m) => ({ char: m.index, width, height }));
function setObjects(text, { width = 100, objectWidth = 30, objectHeight = 20, modifiers = [], ...style } = {}) {
  const paragraph = {
    text, objects: objectsIn(text, objectWidth, objectHeight),
    style: { font, fontSize: 10, leading: 12, modifiers: modifiers.map((m) => (typeof m === "string" ? { id: m, enabled: true, params: {} } : { enabled: true, params: {}, ...m })), ...style },
  };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, width, 1000), { checkFast: true, shape: sized, modifiers: registry }).lines;
}

test("an anchored object is a box as wide as the object, and the paragraph keeps its modifiers", () => {
  // The object first, then words: justified, with the object at the line's start.
  const text = `${OBJECT} aa bb cc dd ee ff gg`;
  const lines = setObjects(text, { modifiers: ["justify"] });
  const box = lines[0].items[0];
  assert.equal(box.kind, "box");
  assert.equal(box.width, 30);
  assert.equal(box.x, 0);
  const last = lines[0].items.filter((item) => !item.isSpace).at(-1);
  near(last.x + last.width, 100);
  assert.ok(lines.length > 1);
});

test("an anchored object gets no letter spacing beside it and no glyph scaling", () => {
  const text = `ab${OBJECT}c dd`;
  const lines = setObjects(text, { letterSpacing: { min: 0, desired: 0, max: 0.1 }, glyphScaling: { min: 1, desired: 1, max: 1.1 } });
  const { items, expansions } = lines[0];
  const box = items.findIndex((item) => item.kind === "box");
  assert.equal(box, 2);
  assert.ok(!expansions.some((e) => e.kind === "letter" && (e.after === box - 1 || e.after === box)), "no letter spacing beside it");
  assert.ok(!expansions.some((e) => e.kind === "glyph" && e.after + 1 === box), "no glyph scaling");
  assert.ok(expansions.some((e) => e.kind === "letter" && e.after === 0), "between a and b, as before");
});

test("an anchored object raises its line's ascent, and its leading with auto leading only", () => {
  const text = `aa ${OBJECT} bb cc dd ee ff gg hh`;
  const fixed = setObjects(text, { objectHeight: 40 });
  assert.equal(fixed[0].ascent, 40);
  assert.equal(fixed[0].baseline, 40, "the first line drops below the object");
  assert.equal(fixed[1].baseline - fixed[0].baseline, 12, "fixed leading: the next line as before");
  const auto = setObjects(text, { objectHeight: 40, leading: "auto" });
  assert.equal(auto[0].leading, 40, "auto leading: the object's height, no space above it");
  const noSize = setObjects(text, { objectWidth: 0, objectHeight: 0 });
  assert.equal(noSize[0].ascent, 8, "an object of no size changes nothing");
});

test("runs: the style fills in what runs leave out, later runs win", () => {
  const style = { font, fontSize: 10, leading: 12 };
  const runs = runsOf({ text: "aaaa bbbb", runs: [big(5, 9), { start: 7, end: 20, leading: "auto" }] }, style);
  assert.deepEqual(runs.map(({ start, end, fontSize, leading }) => [start, end, fontSize, leading]),
    [[0, 5, 10, 12], [5, 7, 20, 24], [7, 9, 10, 12]]);
  assert.deepEqual(runsOf({ text: "" }, style).map(({ start, end }) => [start, end]), [[0, 0]]);
});

test("No Break: no line breaks between two characters of No Break text", () => {
  const text = "aaaa bbbb cccc";
  const lines = (runs, more = {}) => setRuns(text, runs, { width: 90, ...more }).map((l) => lineText(text, l));
  assert.deepEqual(lines([]), ["aaaa bbbb", "cccc"]);
  // "bbbb cccc" held together; the break before it is allowed, its space isn't No Break.
  assert.deepEqual(lines([{ start: 5, end: 14, noBreak: true }]), ["aaaa", "bbbb cccc"]);
  // No Break on the words but not the space between them: it may break there.
  assert.deepEqual(lines([{ start: 5, end: 9, noBreak: true }, { start: 10, end: 14, noBreak: true }]), ["aaaa bbbb", "cccc"]);
  // A forced line break inside No Break text still breaks.
  const forced = "aa\u2028bb";
  assert.deepEqual(setRuns(forced, [{ start: 0, end: 5, noBreak: true }]).map((l) => lineText(forced, l)), ["aa", "bb"]);
  // With the paragraph composer too.
  assert.deepEqual(lines([{ start: 5, end: 14, noBreak: true }], { composer: "paragraph" }), ["aaaa", "bbbb cccc"]);
});

test("No Break: no hyphenation inside No Break text, and shaping unchanged", () => {
  const text = "aaaa bbbbbbbbbb";
  const hyphenate = () => [10];
  const set = (runs) => setRuns(text, runs, { hyphenate, hyphenation: { enabled: true } }).map((l) => lineText(text, l));
  assert.deepEqual(set([]), ["aaaa bbbbb-", "bbbbb"]);
  assert.deepEqual(set([{ start: 5, end: 15, noBreak: true }]), ["aaaa", "bbbbbbbbbb"]);
  // A No Break edge inside a word doesn't split it for the shaper.
  const asked = (runs) => {
    const texts = [];
    const shape = (input) => {
      texts.push(JSON.stringify(input.text));
      return sized(input);
    };
    compose({ paragraphs: [{ text, runs, style: { font, fontSize: 10, leading: 12 } }] }, createFrame(0, 0, 100, 1000), { shape, modifiers: registry });
    return texts;
  };
  assert.deepEqual(asked([{ start: 7, end: 15, noBreak: true }]), asked([]));
});

test("auto leading is 120% of the run's size", () => {
  const lines = setRuns("aa BB", [big(3, 5, { leading: "auto" })]);
  near(lines[0].leading, 24);
  near(setRuns("aa", [], { leading: "auto" })[0].leading, 12);
});

for (const composer of ["single-line", "paragraph"]) {
  test(`${composer}: the story's first line sits at its tallest item's ascent`, () => {
    const lines = setRuns("aa BB cc dd ee", [big(3, 5)], { composer });
    assert.deepEqual(lines.map((line) => line.baseline), [16, 28]);
    assert.equal(lines[0].leading, 24);
  });

  test(`${composer}: a taller line is one of its own leadings below the row before`, () => {
    const lines = setRuns("aa bb cc dd EE ff", [big(12, 14)], { composer });
    assert.deepEqual(lines.map((line) => line.baseline), [8, 32]);
    assert.deepEqual(lines.map((line) => line.leading), [12, 24]);
  });

  test(`${composer}: a line found taller is asked for its space again, across its own band`, () => {
    // The rectangle is below the band a line of size 10 asks for on the
    // second row, inside a line of size 20's.
    const frame = { wraps: [{ points: rectangle(50, 30, 50, 5) }] };
    const text = "aa bb cc dd ee FF";
    const lines = setRuns(text, [big(15, 17)], { composer, frame });
    const words = lines.map((line) => text.slice(line.items[0].char, line.items.at(-1).char + 1).trim());
    // "ee FF" fits the second row as asked for, but not once it's asked for
    // with its own height; the paragraph composer evens out the rag.
    assert.deepEqual(words, composer === "paragraph" ? ["aa bb", "cc dd ee", "FF"] : ["aa bb cc dd", "ee", "FF"]);
    assert.deepEqual(lines.map((line) => line.baseline), [8, 20, 44]);
    assert.deepEqual(lines.map((line) => line.span.x1), [100, 100, 50]);
  });
}

test("a space is as wide as its own font's, and a hyphen is in the run of the letter before it", () => {
  const spaced = setRuns("aa BB cc", [big(2, 5)], { width: 200 });
  near(spaced[0].naturalWidth, 20 + 10 + 40 + 5 + 20);
  const text = "aaaa BBBBBBBBBB";
  const lines = setRuns(text, [{ start: 5, end: 15, fontSize: 12 }], {
    width: 120, hyphenate: () => [10], hyphenation: { enabled: true },
  });
  assert.equal(lines[0].break, "hyphen");
  assert.equal(lines[0].items.at(-1).size, 12);
});

// Modifiers by id from the registry, with params, for setRuns.
function stackOf(uses) {
  return uses.map(([id, params = {}]) => ({ id, enabled: true, params }));
}

function setStyled(text, uses, options = {}) {
  const paragraph = { text, style: { font, fontSize: 10, leading: 12, modifiers: stackOf(uses) } };
  const extra = { "test-runs": options.modifier };
  return compose({ paragraphs: [paragraph] }, createFrame(0, 0, options.width ?? 200, 1000),
    { checkFast: true, shape: sized, modifiers: { ...registry, ...extra } }).lines;
}

const sizes = (lines) => lines.flatMap((line) => line.items.filter((item) => !item.isSpace).map((item) => item.size));

test("styleRuns: each modifier gets the runs before it, and returning nothing keeps them", () => {
  const seen = [];
  const modifier = {
    id: "test-runs",
    styleRuns(runs, ctx, params) {
      seen.push(runs.map(({ start, end, fontSize }) => [start, end, fontSize]));
      if (params.keep) return undefined;
      runs[0].fontSize = 99; // a copy: the engine's runs don't change
      return [{ start: 0, end: 2, fontSize: 20 }];
    },
  };
  const lines = setStyled("aa bb", [["test-runs"], ["test-runs", { keep: true }]], { modifier });
  assert.deepEqual(seen, [[[0, 5, 10]], [[0, 2, 20], [2, 5, 10]]]);
  assert.deepEqual(sizes(lines), [20, 20, 10, 10]);
});

test("cascade: the first word largest, each next smaller, down to the paragraph's size", () => {
  const lines = setStyled("aa bb cc dd ee", [["cascading-word-sizes", { largest: 20, factor: 75, leading: "auto" }]], { width: 400 });
  assert.deepEqual(sizes(lines), [20, 20, 15, 15, 11.25, 11.25, 10, 10, 10, 10]);
  near(lines[0].leading, 24);
  const paragraphs = setStyled("aa bb", [["cascading-word-sizes", { largest: 20, factor: 75, leading: "paragraph" }]]);
  near(paragraphs[0].leading, 12);
});

test("size justify: each line at the size that fills it, up to the largest, the last line if asked", () => {
  const text = "aaaaaaaa bbbbbbbb cc";
  const set = (params) => setStyled(text, [["size-justify", params]], { width: 100 });
  const expected = (last) => [...Array(16).fill(12.5), last, last];
  assert.deepEqual(sizes(set({})), expected(50));
  assert.deepEqual(sizes(set({ maxSize: 30 })), expected(30));
  assert.deepEqual(sizes(set({ lastLine: false })), expected(10));
});

// Tabs (plan-typesetting.md 2): the x where the item at char sits.
const xAt = (lines, char) => lines.flatMap((line) => line.items).find((item) => item.char === char).x;

test("tabs: the text after a tab starts, ends, centers or aligns on its character at the stop", () => {
  const set = (text, tabs, options = {}) => setLines(text, { width: 200, tabs, ...options });
  near(xAt(set("ab\tcd", [{ position: 50 }]), 3), 50);
  near(xAt(set("ab\tcd", [{ position: 10 }, { position: 50 }]), 3), 50); // the first stop past the tab
  near(xAt(set("ab\tcd", [{ position: 100, align: "right" }]), 3), 80);
  near(xAt(set("ab\tcd", [{ position: 100, align: "center" }]), 3), 90);
  near(xAt(set("a\t12.5", [{ position: 100, align: "char", char: "." }]), 2), 80);
  near(xAt(set("a\t125", [{ position: 100, align: "char", char: "." }]), 2), 70); // none: its end there
  near(xAt(set("ab\tcd\tef", [{ position: 50 }, { position: 100, align: "right" }]), 6), 80);
  near(xAt(set("ab\tcd", []), 3), 36); // no stops: every interval
  near(xAt(set("ab\tcd", [], { tabInterval: 50 }), 3), 50);
  near(xAt(set("abcd\tef", [{ position: 30 }]), 5), 72); // past the stops: the next interval
  near(xAt(set("ab\tcdefgh", [{ position: 50, align: "right" }]), 3), 72); // too long for its stop: the next
  const centered = set("ab\tcd", [{ position: 50 }], { modifiers: ["align-center"] });
  near(xAt(centered, 3), 50);
  near(xAt(centered, 0), 0); // a line with tabs starts at the span's start
  near(xAt(set("ab\tcd", [{ position: 50 }], { indents: { left: 15 } }), 3), 50); // from the frame's edge, not the indent
});

test("tabs: in justified text only the text after the last tab is justified", () => {
  const text = "ab\tcd ef gh ij kl mn op qr st uv wx yz";
  const lines = setLines(text, { width: 200, tabs: [{ position: 50 }], modifiers: ["justify"] });
  assert.ok(lines.length > 1);
  near(xAt(lines, 3), 50);
  const first = lines[0].items.filter((item) => !item.isSpace);
  const last = first[first.length - 1];
  near(last.x + last.width, 200);
});

test("tabs: a stop past the line's end makes the tab a space; one ending a line has no width", () => {
  const lines = setLines("ab\tcd", { width: 200, tabs: [{ position: 300 }], tabInterval: 0 });
  near(xAt(lines, 3), 25);
  const broken = setLines("aaaaaaaaaa\tbbbbbbbbbb", { width: 150, tabs: [{ position: 140 }] });
  assert.equal(broken[0].break, "tab");
  assert.equal(broken[0].items[broken[0].items.length - 1].width, 0);
});

test("tabs: the left indent is a stop too, for a hanging first line", () => {
  const hanging = { width: 200, indents: { left: 20, firstLine: -20 } };
  near(xAt(setLines("a\tbc", hanging), 2), 20);
  near(xAt(setLines("a\tbc", { ...hanging, tabs: [{ position: 15 }] }), 2), 15); // a stop before it first
  near(xAt(setLines("a\tbc", { ...hanging, tabs: [{ position: 50 }] }), 2), 20);
  near(xAt(setLines("abc\tde", hanging), 4), 36); // past it: the next interval
});

// Lists: the marker's items (char -1) and where the text starts, by
// paragraph. Glyphs' gids are their characters' codes, to read markers.
const shapeCodes = (segment) => shapeWith()(segment).map((item) => ({ ...item, gid: segment.text.charCodeAt(item.char) }));
function setList(paragraphs, { width = 200, ...style } = {}) {
  const lines = compose({
    paragraphs: paragraphs.map(([text, list]) => ({
      text, style: { font, fontSize: 10, leading: 12, modifiers: [], indents: { left: 30, firstLine: -30 }, ...style, list },
    })),
  }, createFrame(0, 0, width, 1000), { checkFast: true, shape: shapeCodes, modifiers: registry }).lines;
  return paragraphs.map((_, p) => {
    const first = lines.find((line) => line.paragraph === p);
    const marker = first.items.filter((item) => item.char === -1);
    return {
      marker: marker.map((item) => String.fromCharCode(item.gid)).join(""),
      x: marker[0]?.x ?? null,
      text: first.items.find((item) => item.char === 0)?.x ?? null,
    };
  });
}

test("lists: a bullet before the first line, its text at the left indent", () => {
  const bullet = { type: "bullet" };
  const [one, two] = setList([["ab cd", bullet], ["ef", { ...bullet, bullet: "-", after: " " }]]);
  assert.deepEqual(one, { marker: "•", x: 0, text: 30 });
  assert.deepEqual(two, { marker: "-", x: 0, text: 10 }); // a space after it (both 5)
  const lines = setList([["aaaaaaaa bbbbbbbb cccccccc", bullet]], { width: 120 });
  assert.equal(lines[0].text, 30);
  const [none] = setList([["ab", bullet]], { indents: {} });
  assert.equal(none.text, 36); // no indent: the next interval
  // The list's tab position: a stop for the marker's tab, before the indent's or past it.
  assert.equal(setList([["ab", { ...bullet, tab: 20 }]])[0].text, 20);
  assert.equal(setList([["ab", { ...bullet, tab: 50 }]])[0].text, 30);
  assert.equal(setList([["ab", { ...bullet, tab: 50 }]], { indents: {} })[0].text, 50);
});

test("lists: numbers count on at each level and start again below", () => {
  const at = (level, more = {}) => ({ type: "number", level, ...more });
  const markers = setList([
    ["a", at(1)], ["b", at(2)], ["c", at(2, { numbers: "a", format: "(^#)" })], ["", at(1)], ["d", undefined],
    ["e", at(1, { numbers: "I" })], ["f", at(2, { numbers: "i" })], ["g", at(1, { numbers: "01" })],
  ]).map((p) => p.marker);
  assert.deepEqual(markers, ["1.", "1.", "(b)", "", "", "II.", "i.", "03."]);
  const started = setList([["a", { type: "number", start: 9 }], ["b", { type: "number", start: 9 }]]);
  assert.deepEqual(started.map((p) => p.marker), ["9.", "10."]);
});

test("lists: a marker aligned at its end or middle where the line starts", () => {
  const [right] = setList([["ab", { type: "number", align: "right" }]], { indents: { left: 30, firstLine: -10 } });
  assert.deepEqual(right, { marker: "1.", x: 0, text: 30 });
  const [center] = setList([["ab", { type: "number", align: "center" }]], { indents: { left: 40, firstLine: -20 } });
  assert.deepEqual(center, { marker: "1.", x: 10, text: 40 });
});

test("a flush space takes all of a justified line's stretch, and justifies a last line", () => {
  for (const justify of ["justify", "semi-justify", "tex-justify"]) {
    const last = setLines("ab cd\u2001e", { modifiers: [justify] });
    near(xAt(last, 3), 25); // the word space as it was
    near(xAt(last, 6), 90); // the last letter at the end
    near(xAt(setLines("ab cd e", { modifiers: [justify] }), 6), 50); // without it, ragged
    const first = setLines("aa bb\u2001cc dd ee", { modifiers: [justify] });
    near(xAt(first, 3), 25);
    near(xAt(first, 6), 55);
    near(xAt(first, 9), 80);
  }
  for (const justify of ["justify", "semi-justify"]) {
    const [line] = setLines("ab cd\u2001e", { modifiers: [justify] });
    near(line.cost, 0); // fill: its stretch costs nothing
  }
  near(xAt(setLines("ab\u2001c"), 3), 25); // ragged: a word space's width
  near(xAt(setLines("ab cd\u2001", { modifiers: ["justify"] }), 3), 25); // trailing: nothing to justify
});

test("justify: a line rags where its word spaces would pass Rag past, or never", () => {
  // "aa bb" justified in 60: its space 20 wide, 400% of 5.
  const set = (params) => setLines("aa bb cccc", { width: 60, modifiers: [{ id: "justify", params }] });
  near(xAt(set({ ragPast: 300 }), 3), 25);
  near(xAt(set({ ragPast: 500 }), 3), 40);
  near(xAt(set({ rag: false, ragPast: 200 }), 3), 40);
  near(xAt(set({}), 3), 40); // 800% at first
  // With letter spacing up to 1 a gap, two gaps: the space 18 wide, 360%.
  const spaced = (ragPast) => setLines("aa bb cccc", {
    width: 60, letterSpacing: { min: 0, desired: 0, max: 0.2 }, modifiers: [{ id: "justify", params: { ragPast } }],
  });
  near(xAt(spaced(350), 3), 25);
  near(xAt(spaced(370), 3), 39); // "bb" 21 wide, its gap stretched
  // Below the maximum word spacing, Rag past leaves the line its stretch.
  const loose = setLines("aa bb cccc", { width: 60, wordSpacing: { min: 1, desired: 1, max: 20 }, modifiers: [{ id: "justify", params: { ragPast: 300 } }] });
  near(xAt(loose, 3), 40);
});

test("justify: the paragraph composer doesn't break a line that rags into several", () => {
  // Lines ending in forced breaks, as a poem's: whatever Rag past, each
  // stays one line, ragged or justified, not one word a line.
  const text = "aa bb\u2028cc dd ee\u2028hh";
  for (const params of [{ ragPast: 150 }, { ragPast: 800 }, { ragPast: 2000 }, { rag: false }]) {
    const lines = setLines(text, { width: 100, composer: "paragraph", wordSpacing: { min: 0.8, desired: 1, max: 1.33 }, modifiers: [{ id: "justify", params }] });
    assert.deepEqual(lines.map((l) => lineText(text, l)), ["aa bb", "cc dd ee", "hh"], JSON.stringify(params));
  }
});

test("fixed spaces keep their width when word spaces stretch or change", () => {
  const shapeSpaces = ({ text }) => [...text].map((char, k) => ({
    kind: "glyph", gid: 0, char: k, font, size: 10, width: char === " " ? 5 : char === "\u2009" ? 2 : 10, ascent: 8, descent: 2,
    isSpace: char === " " || char === "\u2009", x: 0,
  }));
  const justified = setLines("aa\u2009bb cc dd ee", { shape: shapeSpaces, modifiers: ["justify"], wordSpacing: { min: 1, desired: 1, max: 10 }, width: 100 });
  near(xAt(justified, 3), 22); // the thin space as it is
  near(xAt(justified, 9), 80); // the word spaces stretched
  const wide = setLines("aa\u2009bb cc", { shape: shapeSpaces, wordSpacing: { min: 2, desired: 2, max: 2 }, width: 200 });
  near(xAt(wide, 3), 22);
  near(xAt(wide, 6), 52); // a word space twice its width
  near(xAt(setLines("aa \u2009bb", { shape: shapeSpaces, wordSpacing: { min: 2, desired: 2, max: 2 }, width: 200 }), 4), 32); // a run: only the word space doubled
});

test("indent to here: the paragraph's lines after its line start where it's set", () => {
  const text = "1. \u0007aaa bbb ccc ddd eee\nfff";
  const starts = (lines) => lines.map((line) => line.items[0].x);
  for (const composer of ["paragraph", "single-line"]) {
    const lines = setLines(text, { composer });
    assert.deepEqual(lines.slice(0, 3).map((l) => lineText(text, l)), ["1. \u0007aaa bbb", "ccc ddd", "eee"]);
    assert.equal(xAt(lines, 3), 25); // it takes no room
    assert.equal(xAt(lines, 4), 25);
    assert.deepEqual(starts(lines), [0, 25, 25, 0]); // not the next paragraph
  }
  // In place of the left indent; after a tab, at its stop.
  assert.deepEqual(starts(setLines(text, { indents: { left: 10, right: 0, firstLine: 0 } })), [10, 35, 35, 10]);
  const tabbed = "1.\t\u0007aaa bbb ccc ddd eee";
  assert.deepEqual(starts(setLines(tabbed, { tabs: [{ position: 30 }] })), [0, 30, 30]);
  // Where it's set on a justified line, not at its natural spacing.
  const justified = setLines("aa \u0007bb cc dd ee ff gg hh", { modifiers: ["justify"] });
  near(xAt(justified, 3), 80 / 3);
  starts(justified).slice(1).forEach((x) => near(x, 80 / 3));
  // A later one on a later line moves the start again.
  assert.deepEqual(starts(setLines("aa \u0007bbb ccc ddd f\u0007gg hh", { width: 60 })), [0, 25, 25, 25, 35]);
  // Right to left, from the right.
  const rtl = setLines("1. \u0007aaa bbb ccc ddd eee", { direction: "rtl" });
  assert.deepEqual(rtl.map((line) => line.span.x1), [100, 75, 75]);
  assert.equal(xAt(rtl, 4), 65);
});

test("tabs: a right indent tab ends its text at the line's end", () => {
  near(xAt(setLines("ab\u0008cd", { width: 200, tabs: [{ position: 50 }] }), 3), 180);
});

test("tabs: a leader fills the tab on a grid from the frame's edge", () => {
  const lines = setLines("ab\tcd\nabc\tcd", { width: 200, tabs: [{ position: 100, align: "right", leader: "." }] });
  for (const line of lines) {
    const dots = line.items.filter((item) => item.leader);
    assert.ok(dots.length > 0);
    for (const dot of dots) near(dot.x % 10, 0);
    const tab = line.items.find((item) => item.kind === "tab");
    assert.ok(dots.every((dot) => dot.x >= tab.x - 1e-9 && dot.x + dot.width <= tab.x + tab.width + 1e-9));
  }
});

test("tabs: a modifier's required pin that contradicts them is dropped", () => {
  const lines = setLines("ab\tcd ef", { width: 200, tabs: [{ position: 50 }], modifiers: ["center-on-word-space"] });
  near(xAt(lines, 3), 50);
});

test("tabs: right to left, a tabbed line is the left-to-right one mirrored", () => {
  const tabs = [{ position: 50 }, { position: 150, align: "right", leader: "." }];
  const ltr = setLines("ab\tcd\tef", { width: 200, tabs });
  const rtl = setLines("ab\tcd\tef", { width: 200, tabs, direction: "rtl" });
  for (const char of [0, 3, 6]) near(xAt(rtl, char), 200 - xAt(ltr, char) - 10);
  assert.equal(rtl[0].items.filter((item) => item.leader).length, ltr[0].items.filter((item) => item.leader).length);
});

test("the Better Spacing–Fewer Hyphens slider scales the hyphen's penalty", async () => {
  const { hyphenFactor } = await import("../src/engine.js");
  near(hyphenFactor(5), 1);
  near(hyphenFactor(0), 0);
  near(hyphenFactor(7), 1.4);
  near(hyphenFactor(10), 2);
  near(hyphenFactor(undefined), 1);
  const text = "aaaa bbbbbbbbbb";
  const hyphenate = () => [10];
  const penalties = [0, 5, 10].map((weight) => {
    const seen = [];
    const spy = { id: "spy", breakPenalty: (candidate) => { if (candidate.kind === "hyphen") seen.push(candidate.penalty); return 0; } };
    const paragraphs = [{ text, style: { font, fontSize: 10, leading: 12, hyphenation: { enabled: true, weight }, modifiers: [{ id: "spy", enabled: true, params: {} }] } }];
    compose({ paragraphs }, createFrame(0, 0, 100, 1000), { shape: shapeWith(), hyphenate, modifiers: { spy } });
    return seen[0];
  });
  near(penalties[0], 0);
  near(penalties[1], 50);
  near(penalties[2], 100);
});

// Optical Margin Alignment (style.opticalMargin): letters 10 wide at size
// 10, so at an opticalMargin of 10 a glyph hangs its OPTICAL_MARGIN_HANG
// share of 10.
test("optical margin alignment: a line's first and last glyphs hang past its span", () => {
  const text = "“aa bb, cc dd.";
  const lines = setLines(text, { modifiers: ["justify"], opticalMargin: 10 });
  assert.deepEqual(lines.map((l) => lineText(text, l)), ["“aa bb, cc", "dd."]);
  near(lines[0].span.x0, -8); // “ hangs 80% of its width
  near(lines[0].span.x1, 100); // c doesn't
  near(lines[0].items[0].x, -8);
  near(lines[1].span.x0, 0);
  near(lines[1].span.x1, 107); // . hangs 70%
  // At twice the size, twice as far.
  near(setLines(text, { modifiers: ["justify"], opticalMargin: 20 })[0].span.x0, -16);
});

test("optical margin alignment: a line whose last glyph hangs fits more; off, it doesn't", () => {
  const text = "aaaa bbbb.";
  assert.equal(setLines(text, { width: 92 }).length, 2);
  const hung = setLines(text, { width: 92, opticalMargin: 10 });
  assert.deepEqual(hung.map((l) => lineText(text, l)), ["aaaa bbbb."]);
  near(hung[0].span.x1, 99);
});

test("optical margin alignment: an added hyphen hangs; a lead at the start doesn't let the first glyph hang", () => {
  const text = "“aaa bbbbbbbbbb";
  const hyphenate = () => [10]; // bbbbb-bbbbb
  const lines = setLines(text, { hyphenate, hyphenation: { enabled: true }, opticalMargin: 10 });
  assert.equal(lines[0].break, "hyphen");
  near(lines[0].span.x1, 103); // the hyphen, 5 wide, hangs 60%
  const marked = { id: "marked", lineStart: () => ({ text: "¶", space: 2 }) };
  const withLead = compose({ paragraphs: [{ text, style: { font, fontSize: 10, leading: 12, opticalMargin: 10, modifiers: [{ id: "marked", enabled: true, params: {} }] } }] },
    createFrame(0, 0, 200, 1000), { checkFast: true, shape: shapeWith(), modifiers: { ...registry, marked } }).lines;
  near(withLead[0].span.x0, 0);
});

test("center verse: a paragraph's lines, between forced line breaks, centered on a width", () => {
  // Letters 10 wide, spaces 5: lines 40, 110 and 60 wide, on a measure of 200.
  const text = "aaaa\u2028aaaaa aaaa a\u2028aaaaaa  ";
  const ctx = {
    text, frame: { x: 0, y: 0, width: 220, height: 1000 },
    style: { indents: { left: 10, right: 10, firstLine: 0 } },
    measure: (t) => [...t].reduce((sum, c) => sum + (c === " " ? 5 : 10), 0),
  };
  const span = { x0: 10, x1: 210 };
  const x0 = (width, given = ctx) => centerVerse.lineSpan(span, [], given, { width }).x0;
  near(x0(120), 10 + 40);
  // Not so far in that the longest line runs over.
  near(x0(0), 10 + 90);
  // A width as wide as the measure, or wider: flush left.
  near(x0(200), 10);
  near(x0(400), 10);
  // A line as wide as the measure: flush left.
  near(x0(120, { ...ctx, text: "a".repeat(30) }), 10);
});

test("a forced line break ends its line, and only there", () => {
  // The space before the break trails its line; no line starts with the break.
  const text = "aaa \u2028bbb ccc ddd\u2028\u2028eee";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer, width: 200 });
    assert.deepEqual(lines.map((l) => lineText(text, l).replace(/\u2028/g, "")), ["aaa", "bbb ccc ddd", "", "eee"], composer);
    assert.deepEqual(lines.map((l) => l.break), ["line-end", "line-end", "line-end", "end"], composer);
    // Nothing is measured for it: right aligned, the line ends at the span's end.
    const right = setLines(text, { composer, width: 200, modifiers: ["align-right"] });
    near(right[0].items[2].x + right[0].items[2].width, 200);
  }
  // A line too long still breaks before the forced one.
  const long = setLines("aaa bbb ccc\u2028ddd", { width: 70 });
  assert.deepEqual(long.map((l) => lineText("aaa bbb ccc\u2028ddd", l).replace(/\u2028/g, "")), ["aaa bbb", "ccc", "ddd"]);
});

test("center verse: paragraphs of different lines, one edge", () => {
  const text = "aaaa\u2028aa\naaaaaaaa\u2028a\n\naaaaa";
  for (const composer of ["single-line", "paragraph"]) {
    const lines = setLines(text, { composer, width: 200, modifiers: [{ id: "center-verse", params: { width: 100 } }] });
    assert.deepEqual(lines.filter((l) => l.items.length).map((l) => l.items[0].x), [50, 50, 50, 50, 50], composer);
  }
});
