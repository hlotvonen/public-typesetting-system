import { spotHooks } from "./util.js";

// Thin and hair spaces where typography wants them: between initials
// (M. A. Numminen), in dates (25. 3. 2023), between groups of digits
// (10 000), between a number and its unit (100 %, 5 kg, 2,59 €), around a
// ratio's colon (1 : 1), around an em dash (a — b), and where your own
// pattern says; a word or thin space around math signs between numbers
// (3 × 4, 1 − 1 = 0, 55 cm × 40 cm). The defaults are the Finnish
// conventions; turn off what your language doesn't do (English writes 100%,
// and groups digits with commas).
//
// Each works on spaces typed there, and adds one where none is typed, in a
// gap it asks the engine for, without changing the text. Neither shrinks
// nor stretches when a line is justified, and no line breaks there, except
// after an em dash or a math sign. The widths are in word spaces, at the
// paragraph's desired word spacing. The plug-in doesn't ask for gaps yet,
// so there it sets only typed spaces.
//
// Two only keep a line from breaking, the space as it is: inside – –, the
// mark of text left out, and before a suffix after a space (Helsinki–New
// York -lennolle).
//
// Your own pattern is a regular expression, as JavaScript writes them, with
// the u flag, matching where a thin space goes: nothing (a lookbehind and a
// lookahead), or the spaces typed there. (?<=\(=)\s*(?=\S) puts one after
// "(=", (?<=\d)\s*(?=x\d)|(?<=\dx)\s*(?=\d) on both sides of the x in 3x4.
export default {
  id: "spacing-patterns",
  name: "Spacing patterns",
  params: {
    initials: { type: "boolean", default: true, label: "Between initials (M. A.)" },
    dates: { type: "boolean", default: true, label: "In dates (25. 3. 2023)" },
    digits: {
      type: "select", default: "5", label: "Group digits",
      options: [
        { value: "off", label: "Off" },
        { value: "5", label: "5 digits or more (10 000)" },
        { value: "4", label: "4 digits or more (1 000)" },
      ],
    },
    units: { type: "boolean", default: true, label: "Before a unit (100 %, 5 kg, 2,59 €)" },
    math: {
      type: "select", default: "word", label: "Around math signs (3 × 4, 1 − 1)",
      options: [
        { value: "off", label: "Off" },
        { value: "word", label: "Word space" },
        { value: "thin", label: "Thin space" },
      ],
    },
    ratios: { type: "boolean", default: true, label: "Around a ratio's colon (1 : 1, not 3:00)" },
    dashes: { type: "boolean", default: true, label: "Around an em dash (a — b)" },
    omission: { type: "boolean", default: true, label: "Keep – – together" },
    suffixes: { type: "boolean", default: true, label: "No break before a suffix (New York -lennolle)" },
    pattern: { type: "text", default: "", label: "Your own (regular expression)" },
    thin: { type: "number", default: 0.5, min: 0, max: 1, step: 0.01, label: "Thin space (× word space)" },
    hair: { type: "number", default: 0.2, min: 0, max: 1, step: 0.01, label: "Hair space (× word space), at dashes" },
  },

  ...spotHooks(spotsOf),
};

// Day and month, as numbers.
const DAY = "(?:0?[1-9]|[12][0-9]|3[01])";
const MONTH = "(?:0?[1-9]|1[0-2])";

const RULES = {
  initials: [/(?<=(?<![\p{L}\p{N}])\p{Lu}\.)\s*(?=\p{Lu}\.)/gu],
  dates: [
    // 25.|3. and 25. 3.|2023, the month ending the date or a year after it.
    new RegExp(`(?<=(?<![\\p{N}.])${DAY}\\.)\\s*(?=${MONTH}\\.(?:\\s*[0-9]{4}(?![\\p{N}])|(?![\\p{N}])))`, "gu"),
    new RegExp(`(?<=(?<![\\p{N}.])${DAY}\\.\\s*${MONTH}\\.)\\s*(?=[0-9]{4}(?![\\p{N}]))`, "gu"),
  ],
  units: [/(?<=[0-9])\s*(?=(?:%|‰|°[CF]|€|£|¥|kr|mm|cm|km|m|mg|kg|g|ml|cl|dl|l|min|ms|h|s)(?![\p{L}\p{N}]))/gu],
  // Typed digit groups: 1 000 000, not after a decimal comma or point.
  typedDigits: [/(?<=(?<![0-9,.])[0-9]{1,3}(?:\s[0-9]{3})*)\s(?=[0-9]{3}(?![0-9]))/gu],
};
const DASH_BEFORE = /(?<=\S)\s*(?=—)/gu;
const DASH_AFTER = /(?<=\S—)\s*(?=\S)/gu; // not a dash opening a line of dialogue
const OMISSION = /(?<=–)\s+(?=–)/gu;
// A typed space before a hyphen and a lowercase letter, after a word.
const SUFFIX = /(?<=[\p{L}\p{N}])\s+(?=-\p{Ll})/gu;

// Around a math sign between two numbers, the spaces on both sides alike
// (both typed or neither): 1 − 1, 1−1, but not +120, 10× better, nor 0x1F.
// A × may be between a unit and a number (55 cm × 40 cm). Bound before
// the sign; a line may break after it.
function mathSpots(text, width, spots) {
  for (const match of text.matchAll(/(?<=\S)(\s*)([×x+−=±])(\s*)(?=\S)/gu)) {
    const [, before, sign, after] = match;
    if ((before.length > 0) !== (after.length > 0)) continue;
    const at = match.index;
    const end = at + match[0].length;
    const numberBefore = /[0-9]/u.test(text[at - 1]);
    const numberAfter = /[0-9]/u.test(text[end]);
    if (sign === "×" ? !(numberAfter && /[\p{L}\p{N}]/u.test(text[at - 1])) : !(numberBefore && numberAfter)) continue;
    if (sign === "x" && before.length === 0 && text[at - 1] === "0" && !/[0-9]/u.test(text[at - 2] ?? "")) continue;
    spots.push({ start: at, end: at + before.length, width, bind: true });
    spots.push({ start: end - after.length, end, width, bind: false });
  }
}

// Around the colon between two numbers, the spaces on both sides alike: 1:1,
// 16 : 9, not a time (3:00, 10:30: two digits after).
function ratioSpots(text, width, spots) {
  for (const match of text.matchAll(/(?<=(?<![\p{N}:.,])[0-9]+)(\s*):(\s*)(?=([0-9]+)(?![\p{N}:.,]))/gu)) {
    const [whole, before, after, digits] = match;
    if ((before.length > 0) !== (after.length > 0) || digits.length === 2) continue;
    const at = match.index;
    const end = at + whole.length;
    spots.push({ start: at, end: at + before.length, width, bind: true });
    spots.push({ start: end - after.length, end, width, bind: true });
  }
}

function spotsOf(text, params) {
  const spots = [];
  const add = (pattern, width, bind = true) => {
    for (const match of text.matchAll(pattern)) {
      if (/\S/u.test(match[0])) continue;
      spots.push({ start: match.index, end: match.index + match[0].length, width, bind });
    }
  };
  if (params.initials) for (const rule of RULES.initials) add(rule, params.thin);
  if (params.dates) for (const rule of RULES.dates) add(rule, params.thin);
  if (params.units) for (const rule of RULES.units) add(rule, params.thin);
  if (params.digits === "4" || params.digits === "5") {
    for (const rule of RULES.typedDigits) add(rule, params.thin);
    // Untyped: from the right, every three digits of a run that long.
    const runs = new RegExp(`(?<![0-9,.])[0-9]{${params.digits},}(?![0-9])`, "gu");
    for (const match of text.matchAll(runs)) {
      const end = match.index + match[0].length;
      for (let at = end - 3; at > match.index; at -= 3) spots.push({ start: at, end: at, width: params.thin, bind: true });
    }
  }
  if (params.math === "word" || params.math === "thin") mathSpots(text, params.math === "word" ? 1 : params.thin, spots);
  if (params.ratios) ratioSpots(text, params.thin, spots);
  if (params.dashes) {
    add(DASH_BEFORE, params.hair);
    add(DASH_AFTER, params.hair, false);
  }
  if (params.omission) add(OMISSION, null);
  if (params.suffixes) add(SUFFIX, null);
  const own = patternOf(params.pattern);
  if (own) add(own, params.thin);
  return spots;
}

// The expression, global, or null if it's empty or not one.
const compiled = new Map();
function patternOf(source) {
  const key = String(source ?? "");
  if (!compiled.has(key)) {
    let pattern = null;
    try {
      if (key) pattern = new RegExp(key, "gu");
    } catch {
      pattern = null;
    }
    compiled.set(key, pattern);
  }
  return compiled.get(key);
}
