import { addFeatures } from "./util.js";

// OpenType features where typography wants them, found in the text:
// - small caps for words in capitals (MTV, MF DOOM), which set in full
//   capitals shout in running text;
// - small caps for a unit or currency beside a number (3:00 am, 120 °C,
//   2,59 €, $5), which in capitals stands taller than oldstyle figures;
// - superscript for a number right after punctuation, a footnote's
//   (elää).1 → elää).¹);
// - subscript for a number after a capital (B12, H2O), off at first, as it
//   also catches A4 and MP3;
// - fractions (1/2 → ½), off at first, as it also catches 24/7;
// - and your own: a regular expression, as JavaScript writes them, with the
//   u flag, and the features for what it matches, e.g. "smcp" or "onum".
//
// It needs a font with the features (EB Garamond has them all); where the
// font hasn't one, the text is as it was. The paragraph's own features (the
// demo's OpenType features) apply under these.
//
// Web only: in InDesign, a GREP style in the paragraph style does this.
export default {
  id: "opentype-patterns",
  name: "OpenType patterns",
  params: {
    capitals: { type: "boolean", default: true, label: "Small caps for words in capitals (MTV, DOOM)" },
    units: { type: "boolean", default: true, label: "Small caps for a unit by a number (3:00 am, 120 °C, 2,59 €)" },
    footnotes: { type: "boolean", default: true, label: "Superscript for a number after punctuation (elää).¹)" },
    subscripts: { type: "boolean", default: false, label: "Subscript for a number after a capital (B₁₂, H₂O)" },
    fractions: { type: "boolean", default: false, label: "Fractions (1/2)" },
    pattern: { type: "text", default: "", label: "Your own (regular expression)" },
    features: { type: "text", default: "smcp", label: "Its features (smcp, c2sc, onum…)" },
  },

  styleRuns(runs, ctx, params) {
    let out = runs;
    for (const { start, end, features } of spansOf(ctx.text, params)) out = addFeatures(out, start, end, features);
    return out;
  },
};

const SMALL_CAPS = ["smcp", "c2sc"];

const RULES = [
  // Two capitals or more, not starting a word in lowercase (IJssel) nor
  // before a digit (MP3, CO2); a suffix after them (DOOMin, MTV:llä) as it is.
  ["capitals", /(?<![\p{L}\p{N}])(?:\p{Lu}{3,}(?![\p{Lu}\p{N}])|\p{Lu}{2}(?![\p{L}\p{N}]))/gu, ["c2sc"]],
  ["units", /(?<=[0-9][\s.]*)(?:am|pm|AM|PM|a\.m\.|p\.m\.)(?![\p{L}\p{N}])/gu, SMALL_CAPS],
  ["units", /(?<=[0-9]\s*°)[CFK](?![\p{L}\p{N}])/gu, SMALL_CAPS],
  ["units", /(?<=[0-9]\s*)[€$£¥](?![\p{L}\p{N}])|[€$£¥](?=\s*[0-9])/gu, SMALL_CAPS],
  // Not a decimal (1,5), a time (3:00) or a date (25.3.).
  ["footnotes", /(?<=[.,;:!?)\]”’"'»])(?<![0-9][.,:])[0-9]{1,3}(?![\p{N}.,])(?=\s|$|[;:!?)\]”’"'»])/gu, ["sups"]],
  ["subscripts", /(?<=(?<![\p{L}\p{N}])\p{Lu}{1,2})[0-9]{1,2}(?![\p{N}])/gu, ["subs"]],
  ["fractions", /(?<![\p{N}/])[0-9]{1,3}\/[0-9]{1,3}(?![\p{N}/])/gu, ["frac"]],
];

function spansOf(text, params) {
  const spans = [];
  for (const [option, pattern, features] of RULES) {
    if (!params[option]) continue;
    for (const match of text.matchAll(pattern)) spans.push({ start: match.index, end: match.index + match[0].length, features });
  }
  const own = patternOf(params.pattern);
  const features = String(params.features ?? "").split(/[\s,]+/u).filter(Boolean);
  if (own && features.length > 0) {
    for (const match of text.matchAll(own)) {
      if (match[0].length > 0) spans.push({ start: match.index, end: match.index + match[0].length, features });
    }
  }
  return spans;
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
