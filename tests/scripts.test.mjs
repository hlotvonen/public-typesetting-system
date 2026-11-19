// scripts.js: script runs and directions.

import { test } from "node:test";
import assert from "node:assert/strict";
import { continuesSyllable, directionOf, hasHeadline, isJoiningScript, isRtlScript, scriptOf, scriptRuns } from "../src/scripts.js";

const runs = (text) => scriptRuns(text).map(({ start, end, script }) => `${script} ${text.slice(start, end)}`);

test("a character's own script; none for spaces, punctuation, digits and marks", () => {
  assert.equal(scriptOf("a"), "Latn");
  assert.equal(scriptOf("ب"), "Arab");
  assert.equal(scriptOf("א"), "Hebr");
  assert.equal(scriptOf("Ω"), "Grek");
  assert.equal(scriptOf("क"), "Deva");
  for (const char of [" ", ".", "1", "،", "ّ", "￼"]) assert.equal(scriptOf(char), null, char);
});

test("script runs: text in no script takes the script before it, or at the start the first after it", () => {
  assert.deepEqual(runs("Call me, Ishmael."), ["Latn Call me, Ishmael."]);
  assert.deepEqual(runs("“Call” سلام عليكم، x"), ["Latn “Call” ", "Arab سلام عليكم، ", "Latn x"]);
  assert.deepEqual(runs("2026 عام"), ["Arab 2026 عام"]);
  assert.deepEqual(runs("1, 2"), ["Zyyy 1, 2"]);
  assert.deepEqual(runs(""), []);
});

test("script runs: a mark stays with its letter; a closing bracket takes its opener's script", () => {
  assert.deepEqual(runs("لمّا"), ["Arab لمّا"]);
  assert.deepEqual(runs("سلام (Latin) سلام"), ["Arab سلام (", "Latn Latin", "Arab ) سلام"]);
  assert.deepEqual(runs("a (ب) c"), ["Latn a (", "Arab ب", "Latn ) c"]);
});

test("script runs: indices are UTF-16 units", () => {
  const text = "a𝐀ب";
  assert.deepEqual(scriptRuns(text).map(({ start, end }) => [start, end]), [[0, 3], [3, 4]]);
});

test("directions and joining", () => {
  assert.equal(directionOf("  «سلام» hello"), "rtl");
  assert.equal(directionOf("1. hello سلام"), "ltr");
  assert.equal(directionOf("123"), "ltr");
  assert.ok(isRtlScript("Arab") && isRtlScript("Hebr") && !isRtlScript("Latn"));
  assert.ok(isJoiningScript("Arab") && !isJoiningScript("Hebr") && !isJoiningScript("Latn"));
});

test("a letter after an unseen virama continues the syllable before it: a conjunct is one", () => {
  // स्वतन्त्रता: स्व and न्त्र are conjuncts.
  const word = "स्वतन्त्रता";
  const starts = [...word].map((_, k) => k).filter((k) => !continuesSyllable(word, k));
  assert.deepEqual(starts.filter((k) => /\p{L}/u.test(word[k])), [0, 3, 4, 9]);
  assert.ok(continuesSyllable("क्\u200Dष", 3), "with a zero width joiner");
  assert.ok(!continuesSyllable("क्\u200Cष", 3), "not with a non-joiner");
  assert.ok(continuesSyllable("ស្រ", 2), "Khmer's coeng");
  assert.ok(!continuesSyllable("க்க", 2), "Tamil's visible pulli parts them");
  assert.ok(!continuesSyllable("जगत् में", 5), "nor a virama ending a word, before a space");
  assert.ok(hasHeadline("Deva") && hasHeadline("Beng") && !hasHeadline("Taml") && !hasHeadline("Latn"));
});
