// The hyphenator: Liang's algorithm on TeX's patterns, reading pattern
// files (readPatterns), and choosing patterns by language (byLanguage, and
// the demo's patternsFor).

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { byLanguage, createHyphenator, readPatterns } from "../src/hyphenator.js";
import { patternsFor } from "../demo/hyphenation-languages.js";

const read = (path) => readFileSync(new URL(`../${path}`, import.meta.url), "utf8");
const english = createHyphenator(read("hyphenation/hyph-en-us.pat.txt"), read("hyphenation/hyph-en-us.hyp.txt"));
// text with a hyphen at each point.
const shown = (hyphenate, text) => {
  let out = "";
  let last = 0;
  for (const k of hyphenate(text)) {
    out += `${text.slice(last, k)}-`;
    last = k;
  }
  return out + text.slice(last);
};

test("US English: patterns and exceptions", () => {
  assert.equal(shown(english, "hyphenation algorithm"), "hy-phen-ation al-go-rithm");
  assert.equal(shown(english, "associate"), "as-so-ciate"); // an exception
  assert.equal(shown(english, "Table"), "Ta-ble"); // found in lowercase
});

test("a word keeps the marks on its letters, and a letter longer in lowercase doesn't move the points", () => {
  // A hyphen before c, inside a word: "ab\u0301cd" is one word, the
  // combining acute with its b.
  const hyphenate = createHyphenator("1c", "", { leftmin: 1, rightmin: 1 });
  assert.deepEqual(hyphenate("ab\u0301cd"), [3]);
  // İ is two characters in lowercase; the break is still after "İb".
  assert.deepEqual(hyphenate("İbcd"), [2]);
});

test("readPatterns: hyph-utf8's .pat.txt and .hyp.txt", () => {
  assert.deepEqual(readPatterns("﻿.ach4\n.ad4der\n"), { patterns: ".ach4\n.ad4der", exceptions: "", leftmin: null, rightmin: null });
  assert.deepEqual(readPatterns("as-so-ciate\npresent\n"), { patterns: "", exceptions: "as-so-ciate\npresent", leftmin: null, rightmin: null });
});

test("readPatterns: TeX, with hyph-utf8's hyphenmins and comments left out", () => {
  const tex = [
    "% hyphenmins:",
    "%     typesetting:",
    "%         left: 2 # a comment",
    "%         right: 3",
    "\\patterns{",
    "1ba % a comment",
    "2b1c",
    "}",
    "\\hyphenation{ ta-ble }",
  ].join("\n");
  assert.deepEqual(readPatterns(tex), { patterns: "1ba\n2b1c", exceptions: "ta-ble", leftmin: 2, rightmin: 3 });
});

test("readPatterns: LibreOffice's .dic, in its encoding, its last level, without non-standard patterns", () => {
  const dic = "ISO8859-1\nLEFTHYPHENMIN 1\nRIGHTHYPHENMIN 2\n% a comment\n1a\nNEXTLEVEL\n1ä\nc1k/k=k,1,1\n";
  const bytes = Uint8Array.from(dic, (char) => char.charCodeAt(0)); // Latin-1: ä is one byte
  assert.deepEqual(readPatterns(bytes.buffer), { patterns: "1ä", exceptions: "", leftmin: 1, rightmin: 2 });
  assert.throws(() => readPatterns("UTF-8\nLEFTHYPHENMIN 2\n"), /No hyphenation patterns/);
  assert.throws(() => readPatterns(""), /No hyphenation patterns/);
});

test("byLanguage: a language's tag, else its tag without its last subtags; none for no language but the fallback", () => {
  const hyphenate = byLanguage({ "en-gb": () => ["en-gb"], en: () => ["en"] }, () => ["fallback"]);
  assert.deepEqual(hyphenate("", "en-GB"), ["en-gb"]);
  assert.deepEqual(hyphenate("", "en_GB-oxendict"), ["en-gb"]);
  assert.deepEqual(hyphenate("", "en-US"), ["en"]);
  assert.deepEqual(hyphenate("", "fi"), []);
  assert.deepEqual(hyphenate("", undefined), ["fallback"]);
});

test("the demo's patterns for a language", () => {
  assert.equal(patternsFor("en"), "en-us");
  assert.equal(patternsFor("en-GB"), "en-gb");
  assert.equal(patternsFor("de-CH"), "de-1996");
  assert.equal(patternsFor("de-CH-1901"), "de-ch-1901");
  assert.equal(patternsFor("sr-Latn"), "sh-latn");
  assert.equal(patternsFor("fi-FI"), "fi");
  // None for Chinese (not pinyin), Japanese or Thai, nor for no language.
  for (const language of ["zh-Hans", "ja", "th", "", undefined]) assert.equal(patternsFor(language), null);
});
