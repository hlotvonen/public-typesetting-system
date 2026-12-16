// compose(story, frame, options) → { lines, items }
//
// lines are the positioned lines; items are positioned things outside the
// line flow (drop caps, margin notes), none yet.
//
// Pure: no DOM, no globals. Shaping, hyphenation and the modifier registry
// are passed in through options, so this file can be ported to C++ line by
// line.
//
// options = {
//   shape(segment) → Item[],     // shaper.js
//   hyphenate(text, language) → number[], // optional: indices k where text
//                                // may break between text[k - 1] and
//                                // text[k], in a language (BCP 47; undefined
//                                // if the text has none); called once for
//                                // each language a paragraph's runs are in
//   bidi: { levels, trailing },  // optional, bidi.js: mixed directions in a
//                                // paragraph; without it, text in a
//                                // right-to-left script is set right to left
//                                // and everything else in the paragraph's
//                                // direction, with no reordering
//   lineBreaks: { breaks },      // optional, linebreak.js: where lines may
//                                // break (UAX #14, words in Thai and its
//                                // neighbours), at style.lineBreak's
//                                // strictness; without it, after spaces,
//                                // tabs and dashes between words, and
//                                // between Hangul syllables if a word must
//   modifiers: { [id]: Modifier },
//   fast: true,                  // optional: false evaluates every line on
//                                // the general path (fast.js)
//   checkFast: false,            // optional, for tests: evaluates each line
//                                // on both paths and throws if they differ
//   cache: {},                   // optional: kept by the caller between
//                                // composes, the paragraphs' shaping, break
//                                // candidates and the fast path's arrays, for
//                                // as long as what they're made from stays
//                                // the same (cacheOf)
//   stats: {},                   // optional: counts of the composers' work,
//                                // added to (bench/compose.mjs, tests):
//                                // lines evaluated on the general path, on
//                                // the fast path, copies shared, nodes,
//                                // chosen lines built after the fast path,
//                                // paragraph parts taken from the cache
// }

import { findExpansions, solve } from "./solver.js";
import {
  cjkClassAt, continuesSyllable, directionOf, hasHeadline, isJoiningScript, isRtlScript, isUnspacedScript, scriptRuns,
} from "./scripts.js";
import { kashidaPoints } from "./arabic.js";
import { fastLines } from "./fast.js";
import { eachNaturalCenter } from "../modifiers/util.js";

// Word spacing as fractions of the space width, like InDesign's Justification
// settings. Only desired applies to every line; modifiers that justify read
// min and max.
export const DEFAULT_WORD_SPACING = { min: 0.8, desired: 1, max: 1.33 };

// Letter spacing as fractions of the space width, as in InDesign: 0 adds
// nothing between letters. Glyph scaling as fractions of each glyph's width.
// The width axis of a variable font, in the axis's own units; off unless
// enabled, and only for a font that has one.
export const DEFAULT_LETTER_SPACING = { min: 0, desired: 0, max: 0 };
export const DEFAULT_GLYPH_SCALING = { min: 1, desired: 1, max: 1 };
export const DEFAULT_WIDTH_AXIS = { enabled: false };

// Single Word Justification, as InDesign's: how the justifying modifiers set
// a justified line without a word space. "start", "center" and "end" are
// where it goes if its pins can't hold; "full" lets its letter spacing
// stretch past its maximum, as word spaces do on other lines
// (modifiers/util.js).
export const SINGLE_WORD = ["start", "center", "end", "full"];

// Kashida, Arabic's lengthened joins (arabic.js): off unless enabled; max is
// how far one may stretch, in ems of its letter's size. One per word at most.
export const DEFAULT_KASHIDA = { enabled: false, max: 1 };

// Gaps between words in a script written without spaces between them (Thai,
// Lao, Khmer, Myanmar), where options.lineBreaks finds the words: nothing at
// first, stretching up to max ems of the letter's size after word spaces
// have. A justified line with no word spaces stretches them further. With
// distribute, so do the gaps between the letters' clusters inside words, as
// much as those between words (Thai Distributed).
export const DEFAULT_WORD_GAP = { max: 0.25, distribute: false };

// Chinese and Japanese (JLReq 3.2.6, 3.8): autospace puts a quarter em
// between a kanji or kana and a Latin letter or digit beside it, as CSS's
// text-autospace and InDesign's Japanese composer do, shrinking to an eighth
// and stretching to a half (MIXED_SPACE); max is how far the gap between two
// kanji or kana may stretch, in ems, after word spaces and those.
//
// Punctuation's own space (aki, from the font's halt feature: a bracket's
// half em beside its ink) at a line's edges (JLReq 3.1.5, 3.1.9):
// - lineHead, an opening bracket starting a line: "solid" (its aki dropped,
//   JIS X 4051's), "half" (kept) or "first-half" (kept on the paragraph's
//   first line only, as novels set dialogue);
// - lineEnd, a closing bracket, comma, full stop or middle dot ending a line:
//   "jlreq" (its aki kept, or all of it dropped when the line won't fit
//   otherwise) or "jis" (JIS X 4051's: full stops keep theirs, the others are
//   set solid);
// - hang: a comma or full stop may hang past the line's end when the line
//   won't fit with it set solid (ぶら下げ);
// - adjust, how the composers choose between pushing in (a longer line,
//   shrunk) and pushing out (a shorter one, stretched), JLReq 3.8.2: "cost"
//   weighs them as any lines; "push-in-first" never pushes out a line that
//   fits by shrinking, as InDesign's Push In First.
export const DEFAULT_CJK = { autospace: true, max: 0.25, lineHead: "solid", lineEnd: "jlreq", hang: false, adjust: "cost" };
const MIXED_SPACE = { min: 1 / 8, desired: 1 / 4, max: 1 / 2 };

// Indents, in points, as InDesign's: left and right come off every line's
// span, firstLine more off the first line's left (it may be negative).
export const DEFAULT_INDENTS = { left: 0, right: 0, firstLine: 0, lastLineRight: 0 };

// Space Before and Space After, as InDesign's: style.spaceBefore and
// spaceAfter, in points, 0 or more (default 0). Between two paragraphs, the
// first's after and the second's before, both.
function spaceBetween(before, after) {
  const points = (value) => (Number.isFinite(value) ? Math.max(value, 0) : 0);
  return points(before?.spaceAfter) + points(after?.spaceBefore);
}

// Optical Margin Alignment, as InDesign's Story panel sets it for a story:
// style.opticalMargin, a size in points, 0 or none for off. A line's first
// and last visible glyphs hang past its span's start and end, its span
// widened by as much before it's fitted, so punctuation and quotes don't
// dent the margins. How far, for each character: a share of the glyph's
// width at its start and at its end, times opticalMargin over the glyph's
// size. InDesign has its own amounts (IEdgeAlignDict), which the plug-in
// uses; these are close to them, and to microtype's.
export const OPTICAL_MARGIN_HANG = {
  ".": [0, 0.7], ",": [0, 0.7], ":": [0, 0.5], ";": [0, 0.5], "…": [0, 0.4], "!": [0, 0.2], "?": [0, 0.2],
  "-": [0, 0.6], "\u2010": [0, 0.6], "\u00AD": [0, 0.6], "–": [0.4, 0.4], "—": [0.2, 0.2],
  "'": [0.7, 0.7], '"': [0.7, 0.7], "‘": [0.8, 0.8], "’": [0.8, 0.8], "“": [0.8, 0.8], "”": [0.8, 0.8],
  "‚": [0.8, 0.8], "„": [0.8, 0.8], "‹": [0.5, 0.5], "›": [0.5, 0.5], "«": [0.5, 0.5], "»": [0.5, 0.5],
  "(": [0.1, 0], ")": [0, 0.1], "[": [0.1, 0], "]": [0, 0.1], "*": [0.3, 0.3],
  A: [0.05, 0.05], T: [0.05, 0.05], V: [0.05, 0.05], W: [0.05, 0.05], X: [0.05, 0.05], Y: [0.05, 0.05],
  v: [0.05, 0.05], w: [0.05, 0.05], x: [0.05, 0.05], y: [0.05, 0.05],
};
// Points between the default tab stops past a paragraph's last: InDesign's.
export const DEFAULT_TAB_INTERVAL = 36;

// Bullets and numbering, as InDesign's: style.list makes the paragraph a
// list item, its marker set at its first line's start, before its text
// (compose: markerLead). type "bullet" or "number" ("none" for no list);
// bullet, the bullet's text; format, a number's, ^# where the number goes;
// numbers, how it's written: "1", "01", "a", "A", "i" or "I"; start, a
// level's first number; level, from 1: a paragraph's number follows the
// last at its level, and a paragraph at a level ends the levels below it,
// which start again; align, the marker's "left" (its start), "center" or
// "right" (its end) where the line starts; after, what comes after it: a
// tab ("\t"), a space, or nothing (""); tab, InDesign's Tab Position: a
// left stop for the tab after the marker only, in points from the frame's
// edge as the paragraph's, or null for none. An empty paragraph has none
// and isn't counted.
export const DEFAULT_LIST = {
  type: "none", bullet: "•", format: "^#.", numbers: "1", start: 1, level: 1, align: "left", after: "\t", tab: null,
};

// The order in which justification uses its means, as in InDesign: word
// spaces first, then letter spacing, then the width axis, glyph scaling last.
// Kashida comes before word spaces, as in InDesign's Arabic justification;
// it's below 0 so an expansion a modifier makes without a priority (0) stays
// with the word spaces. So does Devanagari's headline, stretched as kashida
// is (the Headline modifier, which may put it after them). Gaps between words written without spaces (Thai) come
// right after word spaces, before letter spacing; so do Japanese–Western
// spacing and then the gaps between kanji and kana, JLReq's order (3.8.4).
// Punctuation's aki only shrinks, the space around middle dots first, then
// beside brackets and commas, then Japanese–Western spacing (3.8.3).
export const PRIORITY = {
  flush: -2, kashida: -1, headline: -1, space: 0, word: 0.5, cluster: 0.5, akiDot: 0.52, aki: 0.55, mixed: 0.6, cjk: 0.7, letter: 1, width: 2, scale: 3,
};

// What a modifier's languageSettings hook may set, for its language.
const LANGUAGE_SETTINGS = ["lineBreak", "cjk", "wordGap"];

// Hyphenation settings, like InDesign's: words of at least minWord letters,
// at least minBefore letters before the hyphen and minAfter after it, at most
// limit hyphenated lines in a row (0: no limit). penalty is the cost of
// breaking at a hyphen, TeX's \hyphenpenalty, times what the Better
// Spacing–Fewer Hyphens slider makes of it (weight, 0 to 10, as InDesign's
// hyphenWeight: hyphenFactor). lastWord false keeps a paragraph's last word
// whole, as InDesign's Hyphenate Last Word unticked. zone, InDesign's
// Hyphenation Zone, in points: a word isn't hyphenated if the line without
// it is ragged by less (0: off); in the paragraph composer, its hyphen's
// penalty counts twice instead (inZone). language, if given, is the
// language (BCP 47, or a name options.hyphenate knows) to hyphenate the
// paragraph's text in, instead of the paragraph's language: text in a run
// of another language of its own is still hyphenated in that one. It
// changes hyphenation only, not shaping or line breaks.
export const DEFAULT_HYPHENATION = {
  enabled: false, minWord: 5, minBefore: 2, minAfter: 2, limit: 3, penalty: 50, weight: 5, capitalized: true, lastWord: true, zone: 0,
};

// What the Better Spacing–Fewer Hyphens slider's weight, 0 to 10, does to a
// hyphen's penalty: nothing at Better Spacing, as it is in the middle, twice
// it at Fewer Hyphens, in steps of a tenth: the weight over 5. Adobe's
// Paragraph Composer set ragged paragraphs at each of the slider's positions
// as these penalties set them (plan-parity.md, Probe B1), still hyphenating
// at Fewer Hyphens. InDesign gives the slider as a factor, the weight over 5
// squared (0 to 4, GetHyphenationPenaltyFactor); this is its square root, so
// the plug-in, given InDesign's, makes the same of it. Past the middle the
// paragraph composer's tolerance grows by it too, so it may take a looser
// line for a hyphen: a line past the tolerance is never tried, and costs
// climb fast enough past it that no penalty alone outweighs them
// (plan-typesetting.md 5.4).
export function hyphenFactor(weight = DEFAULT_HYPHENATION.weight) {
  const w = Number.isFinite(weight) ? Math.min(Math.max(weight, 0), 10) : DEFAULT_HYPHENATION.weight;
  return w / 5;
}

// The paragraph composer's demerits, TeX's: \linepenalty, \adjdemerits,
// \doublehyphendemerits and \finalhyphendemerits, unless the paragraph's
// composerSettings give others. The hyphens' are lower than TeX's, as
// Adobe's Paragraph Composer's are (tests/break-probe.mjs): a hyphen after a
// hyphen costs half as much again as the first, at the usual penalty, and
// one before the last line nothing more.
export const DEFAULT_DEMERITS = { line: 10, adjacent: 10000, doubleHyphen: 1250, finalHyphen: 0 };
// TeX's other settings of its paragraph builder: \looseness (lines more or
// fewer than the best paragraph's) and \emergencystretch (points more
// stretch each line has, for its cost, when no paragraph is set within
// tolerance).
export const DEFAULT_COMPOSER_SETTINGS = { looseness: 0, emergencyStretch: 0, demerits: DEFAULT_DEMERITS };
const COMPOSER_SETTINGS = ["looseness", "emergencyStretch", "demerits"];
// How many shorter lines the paragraph composer tries after the longest one.
const SHORTER_LINES = 6;
// The paragraph composer drops a node whose demerits are this much worse than
// the best at the same break: more than the paragraph's own state (fitness,
// hyphens) can ever win back. Line state and line numbers could in principle
// win back more, so for modifiers that use them this is a heuristic.
function pruneMargin({ adjacent, doubleHyphen, finalHyphen }) {
  return Math.max(adjacent, 0) + Math.max(doubleHyphen, 0) + Math.max(finalHyphen, 0);
}

// Whether a cost is below another by more than rounding: the fast path's
// sums and the solver may round the same cost differently in its last
// bits (plan-performance.md 7.2), so a tie between lines that cost the
// same, such as breaks at either space in a run of them, goes the same way
// on both: to the one found first.
function below(a, b) {
  return a < b && (b === Infinity || b - a > Math.abs(b) * 1e-9);
}
// The paragraph composer goes on from at most this many nodes at a break, the
// best by demerits. Nodes differ in line number and row, so when lines can
// stretch far (kashida, wide word spacing) and every line from a break is
// within tolerance, they multiply with each line, all within pruneMargin,
// until time and memory run out. Also a heuristic.
const MAX_NODES = 8;

// A break penalty this high forbids the break, as in TeX.
export const FORBIDDEN = 10000;

// Spans narrower than this many ems are skipped, unless they're the frame's
// full width: a sliver beside a wrap object can't hold a word.
export const MIN_SPAN_EMS = 3;

// Auto leading, as in InDesign: this much of the font size, unless the
// paragraph style's autoLeading (a fraction of the size, as InDesign's
// Auto Leading percentage: 1.2 is 120%) says otherwise.
export const AUTO_LEADING = 1.2;

const EPSILON = 1e-6;

// A line state no lineEnd gave.
const NO_LINE_STATE = Object.freeze({});

export function compose(story, frame, options) {
  const { shape, hyphenate, bidi = null, lineBreaks = null, modifiers = {} } = options;
  const stats = options.stats ?? null;
  if (stats) for (const key of ["evaluated", "fast", "copied", "nodes", "built", "cached", "reused", "moved"]) stats[key] ??= 0;
  const cache = cacheOf(options.cache, stats);
  // What a paragraph's lines read of the frame, for its key in the cache.
  const frameKey = cache.keeps && (madeFrames.has(frame)
    ? JSON.stringify([frame.x, frame.y, frame.width, frame.height, frame.wraps, frame.side])
    : `frame ${cache.id(frame)}`);
  const lines = [];
  let state = Object.freeze({});
  // Where the next paragraph goes: after the row and span of the last line
  // set (see placeLine), and that slot itself.
  let cursor = { baseline: null, spans: null, spanIndex: 0, fixed: false };
  let lastSlot = null;
  // A right-to-left paragraph is composed in the frame flipped around its
  // centre (axis), so every hook sees its lines start at a span's x0; its
  // lines are flipped back once the paragraph is done. cursorRtl: whether
  // the cursor and lastSlot are in flipped coordinates.
  const axis = 2 * frame.x + frame.width;
  const mirrored = mirrorFrame(frame, axis);
  let cursorRtl = false;
  // The last number of each level of a numbered list, so far (listMarkerOf).
  const listCounts = [];

  story.paragraphs.forEach((paragraph, paragraphIndex) => {
    // The direction asked for: the paragraph's, unless a modifier's
    // direction hook says otherwise, the earliest that does. Then bidi
    // levels, each UTF-16 unit's (null without options.bidi), and the
    // paragraph's own level, which decides its direction. The stack: the
    // style's modifiers, then those its runs carry (rangedStack).
    const stack = [...resolveStack(paragraph.style.modifiers, modifiers), ...rangedStack(paragraph.runs, paragraph.text.length, modifiers)];
    let asked = paragraph.style.direction ?? "ltr";
    let directed = false;
    callEach(stack, "direction", (hook, params) => {
      if (directed) return;
      const value = hook({ paragraphIndex, text: paragraph.text, style: paragraph.style, state }, params);
      if (value === "ltr" || value === "rtl" || value === "auto") {
        asked = value;
        directed = true;
      }
    });
    // A language's settings (LANGUAGE_SETTINGS): the paragraph's, unless a
    // modifier's languageSettings hook says otherwise, the earliest that does,
    // setting by setting.
    const settings = {};
    callEach(stack, "languageSettings", (hook, params) => {
      const value = hook({ paragraphIndex, text: paragraph.text, style: paragraph.style, state }, params);
      for (const key of LANGUAGE_SETTINGS) {
        const given = value?.[key];
        if (given === undefined || given === null) continue;
        if (typeof given === "object") settings[key] = { ...given, ...settings[key] };
        else settings[key] ??= given;
      }
    });
    const lineBreak = ["strict", "normal", "loose"].includes(settings.lineBreak) ? settings.lineBreak : paragraph.style.lineBreak;
    // The paragraph composer's settings (COMPOSER_SETTINGS): the
    // paragraph's, unless a modifier's composerSettings hook gives one, the
    // earliest that does, setting by setting.
    const given = {};
    callEach(stack, "composerSettings", (hook, params) => {
      const value = hook({ paragraphIndex, text: paragraph.text, style: paragraph.style, state }, params);
      for (const key of COMPOSER_SETTINGS) if (value?.[key] !== undefined && value[key] !== null) given[key] ??= value[key];
    });
    const composerSettings = composerSettingsOf({ ...paragraph.style.composerSettings, ...given });
    // The text's bidi levels and script runs. Characters with no direction
    // of their own are set in their run's characterDirection, if it has one
    // (the paragraph's runs', not a modifier's: modifiers restyle the runs
    // after the levels are found).
    const setDirections = forcedDirections(paragraph.text, paragraph.runs);
    const textKey = `${cache.id(bidi)}|${asked}|${setDirections.map((range) => `${range.start}-${range.end}${range.direction}`).join(",")}|${paragraph.text}`;
    const { bidiLevels, scripts } = cache.remember(`text|${textKey}`, () => ({
      bidiLevels: bidi ? bidi.levels(paragraph.text, asked, setDirections) : null, scripts: scriptRuns(paragraph.text),
    }));
    const direction = bidiLevels ? (bidiLevels.level % 2 ? "rtl" : "ltr")
      : asked === "auto" ? directionOf(paragraph.text) : asked;
    const rtl = direction === "rtl";
    const paragraphFrame = rtl ? mirrored : frame;
    if (rtl !== cursorRtl) {
      cursor = flipCursor(cursor, axis);
      lastSlot = lastSlot && flipSlot(lastSlot, axis);
      cursorRtl = rtl;
    }
    // Left and right indents are the frame's physical sides, as InDesign's;
    // flipped, the right one is at the start.
    const indents = { ...DEFAULT_INDENTS, ...paragraph.style.indents };
    const style = {
      composer: "single-line",
      tolerance: 200,
      ...paragraph.style,
      direction,
      lineBreak,
      composerSettings,
      wordSpacing: { ...DEFAULT_WORD_SPACING, ...paragraph.style.wordSpacing },
      letterSpacing: { ...DEFAULT_LETTER_SPACING, ...paragraph.style.letterSpacing },
      glyphScaling: { ...DEFAULT_GLYPH_SCALING, ...paragraph.style.glyphScaling },
      widthAxis: widthAxisOf(paragraph.style),
      kashida: { ...DEFAULT_KASHIDA, ...paragraph.style.kashida },
      wordGap: { ...DEFAULT_WORD_GAP, ...paragraph.style.wordGap, ...settings.wordGap },
      cjk: { ...DEFAULT_CJK, ...paragraph.style.cjk, ...settings.cjk },
      hyphenation: { ...DEFAULT_HYPHENATION, ...paragraph.style.hyphenation },
      indents: rtl ? { ...indents, left: indents.right, right: indents.left } : indents,
      singleWord: SINGLE_WORD.includes(paragraph.style.singleWord) ? paragraph.style.singleWord : "start",
      features: featureList(paragraph.style.features),
      listMarker: listMarkerOf(paragraph.style.list, paragraph.text, listCounts),
      autoLeading: autoLeadingOf(paragraph.style),
    };
    // Text shaped on its own, in the paragraph's style, or in a run's.
    const styleRun = resolveRun(coverRuns("", [], style)[0], style);
    const shapeText = (text, run = styleRun) => shapeSpan(
      textInfo(text, direction, bidi), 0, text.length, shapingStyleOf(paragraph.style, { ...styleRun, ...run }), style,
      shape, run.font === style.font,
    ).map((item) => ({ ...item, leading: run.leading }));
    // The width of some text in the paragraph's style, for hooks that need to
    // know whether something fits.
    const measured = new Map();
    const measure = (text) => {
      if (!measured.has(text)) measured.set(text, shapeText(text).reduce((sum, item) => sum + item.width, 0));
      return measured.get(text);
    };
    const nextText = story.paragraphs[paragraphIndex + 1]?.text ?? null;
    // Hooks' contexts: base and more, with ctx.paragraphIndex. While the
    // paragraph may be kept, reading that, or a line's paragraph, is watched:
    // one whose hooks read neither is kept for any index (readsIndex).
    const tracks = cache.keeps;
    let readsIndex = false;
    const indexed = (ctx) => (tracks
      ? Object.defineProperty(ctx, "paragraphIndex", { get() { readsIndex = true; return paragraphIndex; }, enumerable: true, configurable: true })
      : Object.assign(ctx, { paragraphIndex }));
    // Some text's glyphs, in the paragraph's style with a run's attributes
    // over it, for hooks that set or draw text (demo only).
    const shapeOver = (text, run) => shapeText(text, { ...styleRun, ...run });
    const base = { text: paragraph.text, nextText, style, frame: paragraphFrame, state, measure, shape: shapeOver };

    // The paragraph's text with its script runs and bidi levels.
    const info = { text: paragraph.text, scripts, levels: bidiLevels?.levels ?? null, set: bidiLevels?.set ?? null, direction };

    // Text the font can't set goes in the first fallback font that can. Then
    // modifiers may restyle the runs before they're shaped. Each gets the
    // runs before it, covering the text, as copies.
    let givenRuns = withFallbacks(info, coverRuns(paragraph.text, paragraph.runs, style), style.fallbackFonts ?? []);
    callEach(stack, "styleRuns", (hook, params) => {
      givenRuns = coverRuns(paragraph.text, hook(givenRuns.map((run) => ({ ...run })), indexed({ ...base }), params) ?? givenRuns, style);
    });
    const runs = givenRuns.map((run) => resolveRun(run, style));
    // Where the hyphenator would break the text, in its runs' languages,
    // whatever the hyphenation settings, for hooks (gaps, decorate) that
    // want its syllables.
    let points = null;
    const hyphenationPoints = () => (points ??= hyphenate ? hyphenationPointsOf(paragraph.text, runs, hyphenate, style) : []);
    // The runs as shaped: neighbors that differ only in No Break are one, so
    // it doesn't change how the text is kerned or ligated.
    const shapedGiven = shapingRuns(givenRuns);
    const shaped = shapedGiven.map((run) => resolveRun(run, style));
    // The items, from the cache if what shaping reads is as it was: the text
    // and its levels, the runs, and the style's language, width axis and
    // font, and the anchored objects. Items aren't changed after shaping.
    const shapeKey = [
      textKey, cache.id(shape), style.language, JSON.stringify(style.widthAxis), cache.id(style.font),
      shaped.map((run, r) => `${run.start},${run.end},${cache.id(run.font)},${run.fontSize},${run.leading},${shapedGiven[r].leading},${run.features.join(" ")},${JSON.stringify(run.variations)},${CHAR_ATTRIBUTES.map((key) => run[key]).join(",")},${JSON.stringify(run.warichu ?? null)},${rubyKey(run.ruby, cache.id)}`).join(";"),
      JSON.stringify(paragraph.objects ?? []),
    ].join("|");
    const items = cache.remember(`items|${shapeKey}`, () => warichuItems(markAki(
      joinSyllables(shapeRuns(paragraph, info, shaped, style, shape, shapedGiven), paragraph.text), paragraph.text, shape, style.language,
    )));
    const spaceWidth = spaceWidthsOf(usesLetterSpacing(style), shaped, shapeText);
    // Its tab stops, from the frame's edge (the mirrored frame's, right to
    // left), in order, and a left stop at the left indent (the start side's),
    // as InDesign has, for a hanging first line; past them, left stops every
    // tabInterval.
    const tabStops = {
      stops: [...(style.tabs ?? [])].filter((stop) => Number.isFinite(stop?.position)).sort((a, b) => a.position - b.position),
      interval: style.tabInterval ?? DEFAULT_TAB_INTERVAL,
      indent: style.indents.left,
      origin: paragraphFrame.x,
      text: paragraph.text,
    };
    const tabs = paragraph.text.includes(TAB) || paragraph.text.includes(RIGHT_INDENT_TAB) ? tabStops : null;
    // Its list marker (style.list), on its first line: the marker where the
    // line starts, its start there, its middle or its end as it aligns
    // (InDesign's), in the paragraph's font; then what comes after it, a tab
    // to the first stop past the marker (the list's tab position, the left
    // indent's, for a hanging first line, or the paragraph's; a stop's
    // alignment isn't used), a space's width if there's
    // none in the span, or the width of its text. The line's span starts at
    // the marker.
    const marker = style.listMarker;
    const markerLead = (span) => {
      const items = shapeText(marker.text).map((item) => ({ ...item, char: -1 }));
      const width = items.reduce((sum, item) => sum + item.width, 0);
      const x0 = span.x0 - (marker.align === "right" ? width : marker.align === "center" ? width / 2 : 0);
      let space = marker.after ? measure(marker.after) : 0;
      if (marker.after === TAB) {
        const end = x0 + width;
        const stops = marker.tab === null ? tabStops
          : { ...tabStops, stops: [...tabStops.stops, { position: marker.tab, align: "left" }].sort((a, b) => a.position - b.position) };
        const stop = nextTabStop(stops, end - tabStops.origin);
        const at = stop ? tabStops.origin + stop.position : Infinity;
        space = at <= span.x1 + EPSILON ? at - end : measure(" ");
      }
      return { span: { x0, x1: span.x1 }, lead: { items, space, atEnd: false } };
    };
    // Kashida points, even with the paragraph's kashida off, as a modifier
    // may turn it on (the Kashida modifier).
    const noBreakKey = runs.filter((run) => run.noBreak).map((run) => `${run.start}-${run.end}`).join(",");
    const noHyphenationKey = runs.filter((run) => run.noHyphenation).map((run) => `${run.start}-${run.end}`).join(",");
    const breaksKey = `${shapeKey}|${cache.id(hyphenate)}|${JSON.stringify(style.hyphenation)}|${cache.id(lineBreaks)}|${style.lineBreak}|${noBreakKey}|${noHyphenationKey}`;
    const { candidates: breaks, insideBreaks, lastResort, kashidaAt, gapAt: textGaps, warichuBreaks } = cache.remember(`breaks|${breaksKey}`, () => {
      const breaks = breakCandidates(paragraph, items, runs, info.scripts, style, shapeText, hyphenate, lineBreaks);
      // Breaks No Hyphenation and warichu don't allow left out; a warichu's
      // own lines may break where the text may (warichuBreaks: the items a
      // break may come before).
      const held = heldBreaks(paragraph.text, runs);
      const allowed = (list) => (held ? list.filter((candidate) => !held(candidate)) : list);
      const candidates = allowed(breaks.candidates);
      const inside = allowed(breaks.inside);
      const warichuBreaks = items.some((item) => item.warichu)
        ? new Set(breaks.candidates.filter((c) => c.kind !== "hyphen" && items[c.end]?.warichu).map((c) => items[c.end])) : null;
      return {
        candidates, insideBreaks: inside, kashidaAt: kashidaItems(info.text, items, shapeText),
        lastResort: allowed(lastResortBreaks(info.text, items, candidates, inside)),
        gapAt: gapItems(paragraph.text, items, breaks.candidates),
        warichuBreaks,
      };
    });
    // And the gaps the stack's gaps hooks ask for, where no space is typed.
    const wanted = [];
    callEach(stack, "gaps", (hook, params) => {
      const value = hook({ paragraphIndex, text: paragraph.text, style: paragraph.style, state, hyphenationPoints }, params);
      if (Array.isArray(value)) wanted.push(...value);
    });
    const gapAt = wanted.length > 0 ? askedGaps(items, textGaps, wanted) : textGaps;
    // With punctuation ending a line, a candidate for each way it may end
    // (endWays): keeping its aki, dropping it, hanging.
    const candidates = cache.remember(`ends|${breaksKey}|${JSON.stringify(style.cjk)}`, () => endWays(breaks, items, style.cjk));
    // The candidates at forced line breaks, by their index in candidates.
    const forced = candidates.flatMap((c, n) => (c.kind === "line-end" ? [n] : []));
    // The tatweel a kashida is drawn with, in an item's font and size.
    const tatweels = new Map();
    const tatweelOf = (item) => {
      const key = `${runs.findIndex((run) => run.font === item.font)}|${item.size}`;
      if (!tatweels.has(key)) {
        const [tatweel] = shapeText("\u0640", { font: item.font, fontSize: item.size, leading: item.leading });
        tatweels.set(key, tatweel && tatweel.gid !== 0 && tatweel.width > 0 ? tatweel : null);
      }
      return tatweels.get(key);
    };
    // An empty line's height is the paragraph end's run's.
    const endRun = runs[runs.length - 1];
    const endHeight = {
      ascent: endRun.font.ascender * endRun.fontSize, descent: -endRun.font.descender * endRun.fontSize, leading: endRun.leading,
    };
    const paragraphCtx = indexed({ ...base, lineState: Object.freeze({}), lineIndex: 0, startChar: 0, isLastLine: false, span: null });
    // Tentative lines evaluated from one break, by candidate, then by span,
    // lead and line state, so the paragraph composer evaluates each once
    // rather than once a node: nodes there that differ in line number or row
    // get copies, each with its own positions and lineEnd. Off for the rest of
    // the paragraph once a hook reads a line's number or baseline while it's
    // evaluated (alternate-left-right-rag, rag-shaper and those that ask for the first line
    // do), since lines then differ by them.
    const evaluated = { at: -1, lines: new Map(), off: false, ends: new Map() };
    // Emergency stretch each line's cost counts, in points: 0 but on the
    // paragraph composer's second pass (composerSettings.emergencyStretch).
    let emergency = 0;
    // A line's visual order and levels, when its text runs both ways: never
    // in a paragraph whose text is all at its own level.
    const mixed = bidiLevels !== null && bidiLevels.levels.some((value) => value !== bidiLevels.level);
    const visualOf = mixed ? (line) => {
      const level = lineLevels(line, info, bidiLevels.level, bidi.trailing);
      const order = visualOrder(level, bidiLevels.level);
      return order && { order, level };
    } : null;
    // lineEnd hooks may change a line's items, so lines that share an
    // evaluation get their own copies of them (deepCopies).
    const lineEnds = stack.some(({ modifier }) => modifier.lineEnd);
    const deepCopies = lineEnds;
    const narrows = stack.some(({ modifier }) => modifier.lineSpan);
    // Natural widths for the width search: what the spacing settings make
    // of the items.
    const spacing = ["wordSpacing", "letterSpacing", "glyphScaling", "kashida", "wordGap", "cjk"].map((key) => JSON.stringify(style[key])).join("|");
    const widths = cache.remember(`widths|${breaksKey}|${spacing}`, () => naturalWidths(items, style, spaceWidth));

    // The stack's glue, a space at a time (plan-performance.md 5.8). Its ctx
    // has nothing about the line, so a space gets the same on every line
    // it's on but the last; whether a hook asks if it's the last is noted,
    // so a paragraph whose glue doesn't is glued once.
    const glues = stack.filter(({ modifier }) => modifier.glue);
    let readsLast = false;
    // A warichu's gaps glued as the line's are, when its lines are set
    // (warichuItem): a run of its word spaces, or the gap between two of
    // its letters (count 0) before char, in its size; what glue makes of
    // it, { natural, stretch } (stretch 0 where a hook holds it).
    const warichuGlued = new Map();
    const warichuGlue = (natural, count, char, em) => {
      const kind = count > 0 ? "space" : "letter";
      const e = {
        after: -1, count, kind, natural, shrink: 0, stretch: 1, priority: count > 0 ? PRIORITY.space : PRIORITY.letter,
        limits: { shrink: 0, stretch: 1 }, em,
      };
      if (glues.length === 0) return e;
      const key = `${kind}|${char}|${natural}|${em}`;
      if (!warichuGlued.has(key)) {
        const glued = glueSpace(e, char, false);
        warichuGlued.set(key, { natural: Math.max(glued.natural, 0), stretch: Math.max(glued.stretch, 0) });
      }
      return warichuGlued.get(key);
    };
    const glueContexts = [false, true].map((isLastLine) => Object.defineProperty({ text: paragraph.text, style, measure, shape: shapeOver, hyphenationPoints }, "isLastLine", {
      get() { readsLast = true; return isLastLine; }, enumerable: true,
    }));
    // The expansion e glued, char being where it is in the text: the hooks
    // get a copy of what they may read and change (modifiers/README.md).
    const glueSpace = (e, char, isLastLine) => {
      const limits = e.limits && { ...e.limits };
      if (limits?.more) limits.more = limits.more.map((part) => ({ ...part }));
      const space = {
        kind: e.kind, natural: e.natural, shrink: e.shrink, stretch: e.stretch, priority: e.priority, limits, char,
      };
      if (e.more) space.more = e.more.map((part) => ({ ...part }));
      if (e.em !== undefined) space.em = e.em;
      if (e.unit !== undefined) space.unit = e.unit;
      if (e.ligature) space.ligature = { width: e.ligature.width };
      if (e.fallback) space.fallback = true;
      for (const { modifier, params } of glues) modifier.glue(space, glueContexts[isLastLine ? 1 : 0], params);
      // A kashida inside a ligature a hook breaks (unligate) holds the
      // unligated word's extra width from the start, so its tatweel grows
      // from nothing.
      space.unligate = Boolean(e.ligature && space.unligate);
      if (space.unligate) space.natural = (e.ligature.held ?? 0) + e.ligature.width;
      space.gather = Boolean(space.gather);
      return space;
    };
    const glued = (e, char, isLastLine) => {
      if (glues.length === 0) return e;
      const { kind, natural, shrink, stretch, priority, more, overstretch, unligate, gather } = glueSpace(e, char, isLastLine);
      return { ...e, kind, natural, shrink, stretch, priority, more, overstretch, unligate, gather };
    };
    // A built line's expansions, glued in place.
    const glueLine = (line, isLastLine) => {
      if (glues.length === 0) return;
      for (const e of line.expansions) {
        const space = glueSpace(e, line.items[e.after + 1]?.char ?? -1, isLastLine);
        e.kind = space.kind;
        e.natural = space.natural;
        e.shrink = space.shrink;
        e.stretch = space.stretch;
        e.priority = space.priority;
        e.more = space.more;
        e.overstretch = space.overstretch;
        e.unligate = space.unligate;
        e.gather = space.gather;
      }
    };


    callEach(stack, "paragraphStart", (hook, params) => hook(paragraphCtx, params));

    // Space Before and Space After (spaceBetween): between this paragraph
    // and the one before, that one's after and this one's before, the
    // first row down by both, on a row of its own; none before the story's
    // first line, as InDesign has none at a frame's top.
    const between = cursor.baseline === null ? 0 : spaceBetween(story.paragraphs[paragraphIndex - 1]?.style, paragraph.style);
    const spaced = between > 0 ? { baseline: cursor.baseline + between, spans: null, spanIndex: 0, fixed: false } : cursor;
    // Modifiers may move the paragraph's first baseline, e.g. back onto the
    // previous paragraph's last line. On that line's row it starts in that
    // line's span, on any other row in its first.
    const firstHeight = items.length > 0 ? heightOf(items[0]) : endHeight;
    const proposed = placeLine(paragraphFrame, spaced, firstHeight, style).baseline;
    let moved = proposed;
    callEach(stack, "firstBaseline", (hook, params) => {
      moved = hook(moved, paragraphCtx, params) ?? moved;
    });
    const start = moved === proposed ? spaced : {
      baseline: moved, spans: null, spanIndex: lastSlot && moved === lastSlot.baseline ? lastSlot.spanIndex : 0, fixed: true,
    };

    // The paragraph as composed before, if all that composing it reads is
    // as it was (plan-performance.md 5.4): its text, shaping and breaks, its
    // style, its modifiers and their params, the frame, where it starts, the
    // story's state, the next paragraph's text and its index. Hooks give the
    // same for the same (modifiers/README.md, Rules), so their lines, line
    // states and paragraphEnd's state are kept with it. Callers get copies.
    // In a frame whose rows are all alike, a paragraph's lines are the same
    // on any row, so where it starts is keyed without its baseline: its
    // lines are moved to where it starts now, wherever firstBaseline hooks
    // put that, unless a hook read a line's baseline (readsBaseline) or a
    // line would go over or back from the frame's end.
    const stackKey = stack.map(({ modifier, params }) => `${cache.id(modifier)}:${JSON.stringify(params)}`).join(";");
    const shifts = cache.keeps && paragraphFrame.uniform === true && cursor.baseline !== null;
    const startKey = shifts ? `moved ${JSON.stringify({ ...start, baseline: null })}` : JSON.stringify(start);
    const paragraphKey = cache.keeps && [
      "paragraph", breaksKey, spacing, styleKey(style, cache), stackKey,
      frameKey, startKey, JSON.stringify(state), nextText,
    ].join("\n");
    const kept = paragraphKey && cache.recall(paragraphKey);
    // A kept paragraph that starts elsewhere: each of its lines placed from
    // where it starts now as it was before, with the height it was placed
    // with, so its baselines are what composing it there gives, not ones
    // moved by a difference that rounds.
    const slots = kept && shifts && start.baseline !== kept.baseline ? [] : null;
    if (slots) {
      let at = start;
      for (const height of kept.heights) {
        const slot = placeLine(paragraphFrame, at, height, style);
        slots.push(slot);
        at = afterSlot(slot);
      }
    }
    if (kept && (kept.paragraphIndex === paragraphIndex || !kept.readsIndex) && (!slots || (!kept.readsBaseline
      && kept.lines.every((line, k) => oversetAt(slots[k].baseline, line, frame) === Boolean(line.meta.overset))))) {
      if (stats) {
        stats.reused++;
        if (slots) stats.moved++;
      }
      kept.lines.forEach((line, k) => {
        const copy = copyComposed(line);
        if (slots) copy.baseline = slots[k].baseline;
        copy.paragraph = paragraphIndex;
        lines.push(copy);
      });
      state = kept.state;
      lastSlot = slots ? slots[slots.length - 1] : kept.lastSlot;
      cursor = slots ? afterSlot(lastSlot) : kept.cursor;
      return;
    }
    // Lines tried without being built, measured from the totals of what
    // glue made of the paragraph's expansions (fast.js), unless a hook
    // needs every tried line built: lineEnd and fitsLine read it. Only the
    // lines a composer chooses are built, after it's done (build).
    const warichu = warichuBreaks && { breaks: warichuBreaks, glue: warichuGlue };
    const summed = options.fast !== false && !stack.some(({ modifier }) => modifier.lineEnd || modifier.fitsLine) && !warichuBreaks;
    const fast = summed && cache.remember(cache.keeps ? `sums|${breaksKey}|${styleKey(style, cache)}|${stackKey}` : "", () => fastLines({
      items, text: paragraph.text, levels: bidiLevels?.levels ?? null, level: bidiLevels?.level ?? 0,
      expansions: [
        ...wordSpaces(items, style),
        ...(usesLetterSpacing(style) ? letterSpaces(items, style, spaceWidth, []) : []),
        ...(usesGlyphExpansions(style) ? glyphExpansions(items, style) : []),
        ...kashidas(items, 0, 0, items.length, kashidaAt, style),
        ...gaps(items, 0, 0, items.length, gapAt, style, spaceWidth),
      ],
      glue: (e, isLastLine) => glued(e, e.held === undefined ? items[e.after + 1].char : -1, isLastLine),
      sameLast: () => !readsLast,
      headTrim: (first, i) => headTrimOf(items[first], i, style.cjk),
      early: PRIORITY.akiDot,
      // A hyphen's expansions: its letter gap after the line's last item,
      // and its glyph's, with the width it holds.
      tailOf: ({ end, pre }) => {
        const local = [items[end - 1], ...pre];
        return [
          ...(usesLetterSpacing(style) ? letterSpaces(local, style, spaceWidth, []) : []),
          ...(usesGlyphExpansions(style) ? glyphExpansions(local, style).filter((e) => e.after >= 0) : []),
        ].map((e) => ({ ...e, held: e.count > 0 ? local[e.after + 1].width : 0 }));
      },
    }));

    // Whether a hook read or set a line's baseline, while its lines may be
    // moved later, or its paragraph: call() with subjects' baselines and
    // paragraphs watched, if the stack has any of those hooks. A watched
    // line is slower to read after.
    let readsBaseline = false;
    const watched = (subjects, hooks, call) => {
      if (!tracks || !stack.some(({ modifier }) => hooks.some((name) => modifier[name]))) return call();
      const reads = { baseline: false, paragraph: false };
      for (const line of subjects) {
        if (shifts) watch(line, "baseline", line.baseline, reads);
        watch(line, "paragraph", line.paragraph, reads);
      }
      const result = call();
      for (const line of subjects) {
        if (shifts) settle(line, "baseline", reads);
        settle(line, "paragraph", reads);
      }
      if (reads.baseline) readsBaseline = true;
      if (reads.paragraph) readsIndex = true;
      return result;
    };

    // What hooks read of a tried line that decides what may be shared or
    // kept: its number, baseline and paragraph, noted by getters on its ctx
    // and its light line while it's tried (fit) or built.
    const reads = { lineIndex: false, baseline: false, paragraph: false };
    const noReads = () => Object.assign(reads, { lineIndex: false, baseline: false, paragraph: false });
    const noteReads = () => {
      if (reads.baseline) readsBaseline = true;
      if (reads.paragraph) readsIndex = true;
    };
    // A line's ctx, one for each place a line may go from a break, last or
    // not, made when first asked for.
    const onIndex = () => { readsIndex = true; };
    const lineContext = (fields, isLastLine) => new LineContext(base, fields, isLastLine, paragraphIndex, reads, onIndex);
    // lineSpan's and lineStart's ctx. They're asked once for each place a
    // line may go from a break, before its lines are tried, so a read of
    // lineIndex there turns sharing off for the paragraph, as one while a
    // line is tried does: lines from one break then differ by their number.
    const spanContext = ({ lineIndex, ...fields }) => Object.defineProperty(indexed({ ...base, ...fields }), "lineIndex", {
      get() {
        evaluated.off = true;
        evaluated.lines.clear();
        return lineIndex;
      },
      enumerable: true, configurable: true,
    });
    // Where a line no pin holds sits: the earliest align a hook gives, 0 if none.
    const alignOf = (line, ctx) => {
      for (const { modifier, params } of stack) {
        const align = modifier.align?.(line, ctx, params);
        if (align !== undefined) return align;
      }
      return 0;
    };
    // The rag hooks' settings on a light line, each seeing the ones before.
    const rags = stack.filter(({ modifier }) => modifier.rag);
    const ragOn = (light, ctx) => {
      for (const { modifier, params } of rags) {
        const rag = modifier.rag(light, ctx, params);
        if (!rag) continue;
        if (rag.zone !== undefined) light.ragZone = rag.zone;
        if (rag.target !== undefined) light.ragTarget = rag.target;
        if (rag.lastLine !== undefined) light.ragLastLine = Boolean(rag.lastLine);
      }
    };
    // Each modifier's pins are a group, kept or dropped together, but for
    // those marked alone: each of those is its own group, after the
    // modifier's.
    const pinners = stack.filter(({ modifier }) => modifier.pins);
    const pinsOn = (light, ctx) => {
      const groups = [];
      for (const { modifier, params } of pinners) {
        const pins = modifier.pins(light, ctx, params) ?? [];
        if (!pins.some((pin) => pin.alone)) {
          groups.push(pins);
          continue;
        }
        groups.push(pins.filter((pin) => !pin.alone));
        for (const pin of pins) if (pin.alone) groups.push([pin]);
      }
      return groups;
    };
    // A line tried without building it: its hooks on a light line made from
    // its sums, and solved from them (fast.js). Null if two anchors are too
    // near equally near to tell which a pin holds: it's built instead.
    const measureLine = (sums, ctx, setup, candidate) => {
      const { total } = sums;
      const light = new LightLine(setup.span, sums.natural, total.rawShrink, total.infinite > 0 ? Infinity : total.rawStretch,
        candidate.char, setup.slot.baseline, paragraphIndex, reads, alignOf, ctx);
      light.spaces = { natural: total.spaceNatural, stretch: total.spaceStretch };
      light.soft = { natural: total.softNatural, stretch: total.softStretch };
      ragOn(light, ctx);
      const groups = pinsOn(light, ctx);
      let points = null;
      for (const group of groups) {
        for (const pin of group) {
          if (pin.at === "start" || pin.at === "end") continue;
          // A pin by item or expansion index (the API before 5.8) only the
          // solver holds: the line is built.
          if (pin.at !== "space" && pin.at !== "letter") return null;
          const point = fast.anchor(sums, pin);
          if (point === null) return null;
          (points ??= new Map()).set(pin, point);
        }
      }
      const result = fast.solve(sums, groups, (pin) => points?.get(pin) ?? null, light, ctx.isLastLine, setup.span, emergency);
      result.ascent = sums.ascent;
      result.leading = sums.leading;
      return result;
    };
    // A built line tried or set: glued, its hooks on a light line made from
    // it, its anchors found on it, and solved (solver.js), costs only unless
    // positions; place() solves it again with them. Its align is read at
    // once: copies share its positions, so a hook that reads the line's
    // number there must turn sharing off while it's tried. It fits if the
    // solver can set it and every fitsLine agrees.
    const evaluateBuilt = (line, ctx, candidate, baseline, positions) => {
      glueLine(line, ctx.isLastLine);
      if (line.tabs) setTabs(line); // glue may change natural widths
      line.naturalWidth = naturalWidth(line.items, line.expansions);
      let shrink = 0;
      let stretch = 0;
      const spaces = { natural: 0, stretch: 0 };
      const soft = { natural: 0, stretch: 0 };
      for (const e of line.expansions) {
        shrink += e.shrink ?? 0;
        stretch += e.stretch ?? 0;
        let own = finiteStretch(e.stretch);
        for (const part of e.more ?? []) {
          shrink += part.shrink ?? 0;
          stretch += part.stretch ?? 0;
          own += finiteStretch(part.stretch);
        }
        if (e.kind === "space" || e.kind === "sentence") {
          spaces.natural += e.natural;
          spaces.stretch += own;
        }
        if (e.overstretch && e.overstretch !== "wordless") {
          soft.natural += e.natural;
          soft.stretch += own;
        }
      }
      const light = new LightLine(line.span, line.naturalWidth, shrink, stretch, candidate.char, baseline, paragraphIndex,
        reads, alignOf, ctx);
      light.spaces = spaces;
      light.soft = soft;
      ragOn(light, ctx);
      line.ragZone = light.ragZone;
      line.ragTarget = light.ragTarget;
      line.ragLastLine = light.ragLastLine;
      line.align = light.align;
      let groups = pinsOn(light, ctx).map((group) => group.map((pin) => anchoredOn(line, pin, paragraph.text) ?? pin));
      if (line.tabPins?.length) {
        // The tabs' pins first; a modifier's that contradicts them is
        // dropped, as a preferred pin that can't be met is.
        groups = [line.tabPins, ...groups.map((group) => group.map((pin) => (pin.required ? { ...pin, required: false } : pin)))];
      }
      const visual = visualOf?.(line);
      const solveWith = (withPositions) => {
        const solveOptions = { isLastLine: ctx.isLastLine, positions: withPositions, extraStretch: emergency };
        return (visual && solveVisually(line, groups, solveOptions, visual)) || solve(line, groups, solveOptions);
      };
      const solution = solveWith(positions);
      let placedSolution = null;
      if (!positions) solution.place = () => (placedSolution ??= solveWith(true));
      const fits = solution.feasible && stack.every(({ modifier, params }) => !modifier.fitsLine || modifier.fitsLine(line, ctx, params));
      return { solution, fits };
    };

    // Optical Margin Alignment (OPTICAL_MARGIN_HANG): how far an item hangs
    // past the line's start, or its end; null for one that doesn't hang,
    // such as a space, which the line's first or last glyph is looked for past.
    const hangs = style.opticalMargin > 0;
    const hangOf = (item, atEnd) => {
      if (item.kind !== "glyph" || item.isSpace) return null;
      const char = item.char >= 0 ? String.fromCodePoint(paragraph.text.codePointAt(item.char)) : "-"; // the added hyphen
      const share = OPTICAL_MARGIN_HANG[char]?.[atEnd ? 1 : 0] ?? 0;
      return share * item.width * style.opticalMargin / (item.size || style.fontSize);
    };
    // A setup whose span is widened by how far a line's first glyph hangs
    // past its start, unless a lead starts it, and its last past its end, its
    // hyphen if it has one, unless a lead ends it.
    const hungSetup = (setup, i, candidate, head) => {
      const { span, lead } = setup;
      const leadAtStart = !lead.atEnd && (lead.items.length > 0 || lead.space > 0);
      let start = 0;
      let end = 0;
      if (head && !leadAtStart) start = hangOf(head[0], false) ?? 0;
      for (let k = i; !head && !leadAtStart && k < candidate.end; k++) {
        const hang = hangOf(items[k], false);
        if (hang !== null) {
          start = hang;
          break;
        }
      }
      if (candidate.pre.length > 0) {
        end = hangOf(candidate.pre[candidate.pre.length - 1], true) ?? 0;
      } else if (!(lead.atEnd && lead.items.length > 0)) {
        for (let k = candidate.end - 1; k >= i; k--) {
          const hang = hangOf(items[k], true);
          if (hang !== null) {
            end = hang;
            break;
          }
        }
      }
      return start > 0 || end > 0 ? { ...setup, span: { x0: span.x0 - start, x1: span.x1 + end } } : setup;
    };

    // Last Line Right Indent: the paragraph's last line's span narrower on
    // the right, the frame's physical side as the other indents: its start,
    // flipped. Hooks still see the slot's in ctx.span, as with hanging.
    const lastLineRight = Math.max(paragraph.style.indents?.lastLineRight ?? 0, 0);
    const lastLineSetup = (setup) => {
      const { x0, x1 } = setup.span;
      const span = rtl ? { x0: Math.min(x0 + lastLineRight, x1), x1 } : { x0, x1: Math.max(x1 - lastLineRight, x0) };
      return { ...setup, span };
    };

    // Line lineIndex of the paragraph, from item i, after cursor (where the
    // line before it went): returns its break candidates, a guess at the
    // longest that fits, and evaluate(candidate) → a tentative line.
    // The Indent to Here items, in order, and the last on the line from item
    // i to item end (-1 if none is): where it's set, from the line's slot's
    // start, is where the paragraph's lines after it start (the entry's
    // indent). Such a line is built, as its positions are needed.
    const heres = [];
    items.forEach((item, k) => { if (item.here) heres.push(k); });
    const hereIn = (i, end) => {
      for (let n = heres.length - 1; n >= 0; n--) if (heres[n] < end) return heres[n] >= i ? heres[n] : -1;
      return -1;
    };

    // indent: where an Indent to Here on a line before put the line's start,
    // from the slot's start (null if none did).
    const lineFrom =({ i, head = null, lineIndex, lineState, hyphens, indent = null }, after) => {
      // A line after a break inside a ligature starts with the rest of it
      // (head), then item i; lines from there are evaluated apart from
      // those from item i itself.
      const at = head ?? i;
      if (evaluated.at !== at) {
        evaluated.at = at;
        evaluated.lines.clear();
        evaluated.ends.clear();
      }
      const stateKey = keyOfState(lineState);
      // Where the line starts in the text.
      const startChar = head ? head[0].char : i < items.length ? items[i].char : paragraph.text.length;
      const headWidth = head ? head.reduce((sum, item) => sum + item.width, 0) : 0;
      // Where the line goes and its span, asked for as if it were `height`
      // tall: { ascent, leading }.
      const setups = new Map();
      const setupFor = (height) => {
        const key = `${height.ascent}|${height.leading}`;
        if (setups.has(key)) return setups.get(key);
        const slot = placeLine(paragraphFrame, after, height, style);
        let span = indented(slot.span, style.indents, lineIndex === 0);
        // An Indent to Here's start, in place of the left indent's.
        if (indent !== null) span = { x0: Math.min(slot.span.x0 + Math.max(indent, 0), span.x1), x1: span.x1 };

        // Modifiers may narrow the span before the line is fitted. They see the
        // items still to be set, starting with the line's first.
        let remaining = null;
        callEach(stack, "lineSpan", (hook, params) => {
          remaining ??= [...(head ?? []), ...items.slice(i)];
          span = hook(span, remaining, spanContext({ lineState, lineIndex, startChar, span }), params) ?? span;
        });

        // The list marker on the first line; or text a modifier sets at the
        // start of the line, such as a paragraph mark, then a fixed space, or
        // at its end, after a fixed space: the earliest defined wins.
        let lead;
        if (lineIndex === 0 && marker) {
          ({ span, lead } = markerLead(span));
        } else {
          let lineStart = null;
          for (const { modifier, params } of stack) {
            lineStart = modifier.lineStart?.(spanContext({ lineState, lineIndex, startChar, span }), params) ?? null;
            if (lineStart) break;
          }
          lead = {
            items: lineStart?.text ? shapeText(lineStart.text).map((item) => ({ ...item, char: -1 })) : [],
            space: Math.max(lineStart?.space ?? 0, 0),
            atEnd: lineStart?.at === "end",
          };
        }
        const leadWidth = lead.items.reduce((sum, item) => sum + item.width, 0) + lead.space;
        // What lines from this break that share it must have in common
        // besides their line state (fit): the span, whole if a hook gave it,
        // and the lead.
        const spanKey = narrows ? JSON.stringify(span) : `${span.x0}|${span.x1}`;
        const shareKey = `${spanKey}|${lead.space}|${lead.atEnd}|${lead.items.map((item) => item.gid).join(",")}`;
        const setup = { height, slot, span, lead, leadWidth, key: shareKey };
        const contexts = [null, null];
        setup.contextFor = (isLastLine) => (contexts[isLastLine ? 1 : 0] ??= lineContext({ lineState, lineIndex, startChar, span }, isLastLine));
        setups.set(key, setup);
        return setup;
      };

      const { limit } = style.hyphenation;
      const hyphenOk = !(limit > 0 && hyphens >= limit);
      // The candidates after i, the same for every node at this break, up to
      // the first forced line break, which the line may not run past.
      if (!evaluated.ends.has(hyphenOk)) {
        const after = items.length === 0 ? 0 : firstAfter(candidates, i);
        const upTo = (forced.find((n) => n >= after) ?? candidates.length - 1) + 1;
        evaluated.ends.set(hyphenOk, candidates.slice(after, upTo).filter((c) => hyphenOk || c.kind !== "hyphen"));
      }
      const ends = evaluated.ends.get(hyphenOk);

      // A tentative line, fitted in the space asked for with the height of
      // its first item. If it turns out taller, its space is asked for again
      // with its own height and it's fitted again, as InDesign does.
      const cache = new Map();
      // An entry: the line (null until built, on the fast path) and its
      // solution, what the composers read of them (cost, glue: the part of it
      // for stretching and shrinking, fitness, dropped: whether pins were
      // dropped, unused: the room it leaves, fits, allowed, penalty), where it goes
      // (slot, setup) and its context.
      const fit = (candidate, setup) => {
        // With Optical Margin Alignment, the line's own span, wider by how
        // far its first and last glyphs hang. Hooks still see the slot's in ctx.span.
        const isLastLine = candidate.end === items.length;
        if (isLastLine && lastLineRight > 0) setup = lastLineSetup(setup);
        if (hangs) setup = hungSetup(setup, i, candidate, head);
        const { slot, span, lead } = setup;
        const sharing = !evaluated.off;
        const key = sharing && `${setup.key}|${stateKey}`;
        const ctx = setup.contextFor(isLastLine);
        const same = sharing && evaluated.lines.get(candidate)?.get(key);
        if (same) {
          if (stats) stats.copied++;
          const { entry: was } = same;
          const line = same.line && copyLine(same.line, slot.baseline, span, deepCopies);
          return {
            i, line, ctx, lineState, lineIndex, slot, setup, solution: was.solution,
            cost: was.cost, glue: was.glue, fitness: was.fitness, dropped: was.dropped, unused: was.unused, fits: was.fits, allowed: was.allowed, penalty: was.penalty,
            shrunk: was.shrunk,
            candidate, head, next: null, height: was.height, fast: was.fast, owned: deepCopies, // a deep copy has its own items
            hereX: was.hereX, indent: was.hereX === undefined ? undefined : was.hereX - slot.span.x0,
          };
        }
        // Tried afresh, noting whether hooks read the line's number or
        // baseline: if they don't, other nodes at this break may share it,
        // and the paragraph may be moved (shifts). On the fast path, without
        // building it.
        noReads();
        const here = hereIn(i, candidate.end);
        const sums = fast && !head && lead.items.length === 0 && !(lead.space > 0) && here < 0 ? fast.lineSums(i, candidate, isLastLine) : null;
        const measured = sums && measureLine(sums, ctx, setup, candidate);
        const make = () => makeLine(paragraphIndex, items, i, candidate, slot.baseline, span, style, spaceWidth, lead, endHeight, kashidaAt, gapAt, tabs, head, warichu);
        let line = null;
        let solution = null;
        let fits;
        if (measured) {
          if (stats) stats.fast++;
          fits = measured.feasible;
          if (options.checkFast) {
            const saved = { ...reads };
            const general = make();
            checkFast(measured, general, evaluateBuilt(general, ctx, candidate, slot.baseline, false), { paragraphIndex, i, candidate, span });
            Object.assign(reads, saved);
          }
        } else {
          if (stats) stats.evaluated++;
          line = make();
          if (sharing || shifts) watch(line, "baseline", slot.baseline, reads);
          if (tracks) watch(line, "paragraph", paragraphIndex, reads);
          ({ solution, fits } = evaluateBuilt(line, ctx, candidate, slot.baseline, lineEnds));
        }
        let penalty = candidate.penalty;
        callEach(stack, "breakPenalty", (hook, params) => {
          penalty += hook(candidate, ctx, params) ?? 0;
        });
        const natural = measured ? sums.natural : line.naturalWidth;
        const edgeOk = !candidate.edge || endsAsAllowed(
          candidate.edge, natural, measured ? sums.total.early : earlyShrink(line.expansions), span.x1 - span.x0,
        );
        const entry = {
          i, line, ctx, lineState, lineIndex, slot, setup, solution,
          cost: measured ? measured.cost : solution.cost.total,
          glue: measured ? measured.glue : solution.cost.glue,
          fitness: measured ? measured.fitness : solution.fitness,
          dropped: measured ? measured.dropped : solution.dropped.length > 0,
          unused: measured ? measured.unused : solution.unused,
          fits, allowed: penalty < FORBIDDEN && edgeOk, penalty, candidate, head, next: null, shrunk: natural > span.x1 - span.x0 + EPSILON,
          height: measured ?? { ascent: line.ascent, leading: line.leading }, fast: Boolean(measured),
        };
        if (here >= 0) {
          entry.hereX = placed(solution).xs[line.lead + (head?.length ?? 0) + here - i];
          entry.indent = entry.hereX - slot.span.x0;
        }
        if (line && (sharing || shifts)) settle(line, "baseline", reads);
        if (line && tracks) settle(line, "paragraph", reads);
        noteReads();
        if (sharing) {
          if (reads.lineIndex || reads.baseline) {
            evaluated.off = true; // hooks read them: no sharing in this paragraph
            evaluated.lines.clear();
          } else {
            if (!evaluated.lines.has(candidate)) evaluated.lines.set(candidate, new Map());
            // Without lineEnd, nothing changes the line until it's chosen, after
            // the paragraph is composed: copies are made from it as nodes take it.
            const kept = line && (lineEnds ? copyLine(line, line.baseline, span, true) : line);
            evaluated.lines.get(candidate).set(key, { entry, line: kept });
          }
        }
        return entry;
      };
      const first = head ? heightOf(head[0]) : i < items.length ? heightOf(items[i]) : endHeight;
      const evaluate = (candidate) => {
        if (!cache.has(candidate)) {
          let setup = setupFor(first);
          let entry = fit(candidate, setup);
          for (let retry = 0; retry < 2 && taller(entry.height, setup.height); retry++) {
            setup = setupFor({
              ascent: Math.max(entry.height.ascent, setup.height.ascent),
              leading: Math.max(entry.height.leading, setup.height.leading),
            });
            entry = fit(candidate, setup);
          }
          cache.set(candidate, entry);
        }
        return cache.get(candidate);
      };

      const { span, leadWidth } = setupFor(first);
      const widthOf = (c) => widths.between(i, c) + leadWidth + headWidth;
      const width = span.x1 - span.x0;
      const guess = guessIndex(ends, widthOf, width);
      // The breaks inside the word after ends[k]; with k -1, the line's first.
      const inside = (k) => {
        const from = k < 0 ? i : ends[k].end;
        const to = ends[k + 1]?.end ?? from;
        const within = [];
        for (let n = firstAfter(insideBreaks, from); n < insideBreaks.length && insideBreaks[n].end < to; n++) {
          within.push(insideBreaks[n]);
        }
        return { ends: within, guess: guessIndex(within, widthOf, width) };
      };
      // The breaks between any two clusters of the line's first word, for
      // when not even part of it fits otherwise (lastResortBreaks).
      const anywhere = () => {
        const to = ends[0]?.end ?? i;
        const within = [];
        for (let n = firstAfter(lastResort, i); n < lastResort.length && lastResort[n].end < to; n++) within.push(lastResort[n]);
        return { ends: within, guess: guessIndex(within, widthOf, width) };
      };
      return { ends, guess, evaluate, inside, anywhere, pushIn: style.cjk.adjust === "push-in-first", zone: style.hyphenation.zone };
    };

    // A tentative line's solution with positions, applied to it.
    const place = (entry) => {
      if (entry.placed) return;
      if (!entry.owned) ownItems(entry.line);
      entry.solution = placed(entry.solution);
      applySolution(entry.line, entry.solution, entry.penalty);
      entry.placed = true;
    };

    // Places a tentative line and runs lineEnd, which gives the next line's
    // state. Returns that state. Without lineEnd hooks, there's nothing to
    // run, and the line is placed only if it's chosen.
    const finish = (entry) => {
      if (entry.next) return entry.next;
      if (entry.fast || !lineEnds) {
        entry.next = NO_LINE_STATE; // no lineEnd on the fast path
        return entry.next;
      }
      place(entry);
      const results = [];
      watched([entry.line], ["lineEnd"], () => callEach(stack, "lineEnd", (hook, params) => results.push(hook(entry.line, entry.ctx, params) ?? {})));
      entry.next = Object.freeze(Object.assign({}, ...results));
      return entry.next;
    };

    // Whether a line's cost is the same on every row and from every line
    // number but the first, so the paragraph composer may merge nodes that
    // differ only in those: on the fast path, in a frame whose rows all have
    // the same spans, while no hook reads a line's number or baseline.
    const rowsAlike = Boolean(fast) && paragraphFrame.uniform === true;
    const composer = {
      items, candidates, insideBreaks, lastResort, style, lineFrom, finish, start, stats, rowsAlike, sharing: () => !evaluated.off,
    };
    let entries = (style.composer === "paragraph" && items.length > 0 && composeParagraph(composer))
      || composeSingleLines(composer);
    // TeX's emergency pass: if the paragraph composer set a line stretched
    // past the tolerance, it composes again with each line's cost counting
    // emergencyStretch more stretch, so the badness is spread over more
    // lines rather than one taking it all. Lines are positioned as ever.
    const { emergencyStretch } = style.composerSettings;
    const strained = style.composer === "paragraph" && emergencyStretch > 0
      && entries.some((entry) => entry.glue > style.tolerance);
    if (strained) {
      emergency = emergencyStretch;
      evaluated.at = -1;
      evaluated.lines.clear();
      evaluated.ends.clear();
      entries = composeParagraph(composer) ?? entries;
    }

    // A line chosen on the fast path, built and set with its hooks and the
    // solver.
    const build = (entry) => {
      const { i, candidate, head, slot, setup, penalty, ctx } = entry;
      const line = makeLine(paragraphIndex, items, i, candidate, slot.baseline, setup.span, style, spaceWidth, setup.lead, endHeight, kashidaAt, gapAt, tabs, head, warichu);
      ownItems(line);
      noReads();
      const { solution } = evaluateBuilt(line, ctx, candidate, slot.baseline, true);
      noteReads();
      applySolution(line, solution, penalty);
      if (stats) stats.built++;
      Object.assign(entry, { line, solution, fast: false, placed: true });
    };

    const paragraphLines = [];
    for (const entry of entries) {
      if (entry.fast) build(entry);
      else place(entry);
      const { line, ctx } = entry;
      if (entry.overflow) line.meta.overflow = true;
      if (emergency > 0) line.meta.emergencyStretch = emergency;
      describe(line, entry.solution, style);
      if (oversetAt(line.baseline, line, frame)) line.meta.overset = true;
      watched([line], ["placeLine"], () => callEach(stack, "placeLine", (hook, params) => hook(line, ctx, params)));
      paragraphLines.push(line);
      lines.push(line);
    }
    const last = entries[entries.length - 1];
    lastSlot = last.slot;
    cursor = afterSlot(last.slot);

    const ctx = indexed({
      ...base, lineState: last.next, lineIndex: paragraphLines.length - 1, startChar: last.ctx.startChar, isLastLine: true,
      span: last.line.span,
    });
    const results = [];
    watched(paragraphLines, ["paragraphEnd"], () => callEach(stack, "paragraphEnd", (hook, params) =>
      results.push(hook(paragraphLines, ctx, params) ?? {})));
    state = Object.freeze(Object.assign({}, ...results));
    for (const line of paragraphLines) {
      line.direction = direction;
      // The letters each stretched headline join is between, which kashidas
      // and leaders inserted move along in the items.
      const joins = line.headlines?.map(({ after, width }) => ({ before: line.items[after], next: line.items[after + 1], width }));
      if (line.leaders?.length) insertLeaders(line, shapeText);
      insertKashidas(line, tatweelOf, (item) => Boolean(line.solvedVisually && bidiLevels
        && (bidiLevels.levels[item.char] - bidiLevels.level) % 2));
      if (bidiLevels) reorderLine(line, info, bidiLevels.level, bidi.trailing);
      if (rtl) flipLine(line, axis);
      if (line.kashidas) spreadKashidas(line);
      if (joins) insertHeadlines(line, joins);
      expandWarichu(line, (item) => (bidiLevels ? bidiLevels.levels[item.char] % 2 === 1 : rtl));
      expandRuby(line);
    }
    // What decorate hooks draw with each line, now its items are where
    // they're drawn; and the paints they set on its items (item.paint), on
    // the line's own copies of them.
    const decorates = stack.some(({ modifier }) => modifier.decorate);
    paragraphLines.forEach((line, lineIndex) => {
      if (!decorates) return;
      const shapes = [];
      line.items = line.items.map((item) => ({ ...item }));
      const ctx = indexed({ ...base, lineIndex, isLastLine: lineIndex === paragraphLines.length - 1, hyphenationPoints });
      watched([line], ["decorate"], () => callEach(stack, "decorate", (hook, params) => {
        const value = hook(line, ctx, params);
        if (Array.isArray(value)) shapes.push(...value.filter((shape) => shape && typeof shape === "object"));
      }));
      if (shapes.length > 0) line.decorations = shapes;
    });
    if (paragraphKey) {
      cache.keep(paragraphKey, {
        lines: paragraphLines.map(copyComposed), state, cursor, lastSlot, baseline: start.baseline, readsBaseline, paragraphIndex, readsIndex,
        heights: entries.map((entry) => entry.setup.height),
      });
    }
  });

  cache.done();
  keepTogether(lines, story, frame);
  return { lines, items: [] };
}

// Keep options, as InDesign's: style.keepWithNext, a number of lines (0 or
// none, off), the paragraph's last line kept in the frame only with that
// many of the next paragraph's first (all of them, if it has fewer); and
// style.keepLines, "all", the paragraph's lines all in one frame, or
// { start, end }, at least start of its first lines together and end of
// its last (none, off). Where the frame ends inside a paragraph, or
// between two kept together, the lines that would break them go on past
// it, with the rest, as if to a next frame: the first of them moved down
// to just below the frame, all after it as far, and all overset. If
// keeping them would move every line, they break where they fall.
function keepTogether(lines, story, frame) {
  const fallen = lines.findIndex((line) => line.meta.overset);
  if (fallen <= 0) return;
  const count = (value) => (Number.isFinite(value) && value >= 1 ? Math.floor(value) : 0);
  const keepsOf = (paragraph) => {
    const style = story.paragraphs[paragraph]?.style ?? {};
    const keep = style.keepLines;
    return {
      withNext: count(style.keepWithNext),
      all: keep === "all",
      start: keep && typeof keep === "object" ? count(keep.start) : 0,
      end: keep && typeof keep === "object" ? count(keep.end) : 0,
    };
  };
  // A paragraph's first and last line's indexes.
  const extent = (paragraph) => {
    const first = lines.findIndex((line) => line.paragraph === paragraph);
    let last = first;
    while (lines[last + 1]?.paragraph === paragraph) last++;
    return { first, last };
  };
  let k = fallen; // the first line past the frame
  for (let guard = 0; k > 0 && guard < lines.length * 4; guard++) {
    const paragraph = lines[k].paragraph;
    const { first, last } = extent(paragraph);
    const keeps = keepsOf(paragraph);
    if (k > first) {
      // Broken inside its paragraph: too few lines before or after, or
      // fewer before than the paragraph before is kept with?
      const before = first > 0 ? keepsOf(lines[first - 1].paragraph).withNext : 0;
      if (keeps.all || k - first < keeps.start || k - first < Math.min(before, last - first + 1)) k = first;
      else if (last - k + 1 < keeps.end) k = Math.max(first, last - keeps.end + 1);
      else break;
      continue;
    }
    // Between paragraphs: the one before kept with this one's first lines,
    // which all go on past the frame.
    if (lines[k - 1] && keepsOf(lines[k - 1].paragraph).withNext > 0) k--;
    else break;
  }
  if (k <= 0 || k >= fallen) return;
  const bottom = frame.y + frame.height;
  const delta = bottom - (lines[k].baseline - lines[k].ascent);
  for (let j = k; j < lines.length; j++) {
    lines[j].baseline += delta;
    lines[j].meta = { ...lines[j].meta, overset: true };
  }
}

// A cache kept in `store` (options.cache) between composes: remember(key,
// make) gives what make() made for that key, in this compose or the one
// before; recall(key) what keep(key, value) kept, or undefined. What this
// compose didn't ask for is dropped at its end (done), so it holds about one
// story. id(object): a number for each font, shaper and such, for keys, held
// weakly. keeps: whether there's a store; without one, nothing is kept.
function cacheOf(store, stats) {
  if (!store) return { keeps: false, id: () => 0, remember: (key, make) => make(), recall: () => undefined, keep() {}, done() {} };
  store.ids ??= new WeakMap();
  store.next ??= 1;
  store.entries ??= new Map();
  const used = new Set();
  return {
    keeps: true,
    recall(key) {
      if (!store.entries.has(key)) return undefined;
      used.add(key);
      return store.entries.get(key);
    },
    keep(key, value) {
      used.add(key);
      store.entries.set(key, value);
    },
    id(object) {
      if (object === null || object === undefined) return 0;
      if (typeof object !== "object" && typeof object !== "function") return String(object);
      if (!store.ids.has(object)) store.ids.set(object, store.next++);
      return store.ids.get(object);
    },
    remember(key, make) {
      used.add(key);
      if (store.entries.has(key)) {
        if (stats) stats.cached++;
        return store.entries.get(key);
      }
      const value = make();
      store.entries.set(key, value);
      return value;
    },
    done() {
      for (const key of store.entries.keys()) if (!used.has(key)) store.entries.delete(key);
    },
  };
}

// Some text with its script runs and bidi levels, in a paragraph of the
// given direction: what shapeSpan takes.
function textInfo(text, direction, bidi) {
  return { text, scripts: scriptRuns(text), levels: bidi ? bidi.levels(text, direction).levels : null, direction };
}

// Rule L2 of UAX #9 on a line set in logical order, from its start: from its
// highest level down to one above the paragraph's, every run of items at
// that level or higher is reversed where it lies. On positions that's a
// reflection within the run's extent, which keeps the glue inside it. The
// paragraph's own level needs no reversal here: a right-to-left paragraph is
// flipped as a whole after this. Before that, rule L1: spaces at the line's
// end take the paragraph's level. Each item gets its level. A line with a
// reversal gets meta.reordered: a pin on an item in a reversed run stays
// where it was solved, while its item moves.
function reorderLine(line, info, base, trailing) {
  const { items } = line;
  const level = lineLevels(line, info, base, trailing);
  items.forEach((item, k) => { item.level = level[k]; });

  const highest = Math.max(base, ...level);
  if (line.solvedVisually) {
    // Solved in visual order (solveVisually): already where they go.
    delete line.solvedVisually;
    if (highest > base) line.meta.reordered = true;
    return;
  }
  for (let at = highest; at > base; at--) {
    for (let k = 0; k < items.length; k++) {
      if (level[k] < at) continue;
      let end = k;
      while (end + 1 < items.length && level[end + 1] >= at) end++;
      reflect(items.slice(k, end + 1));
      k = end;
    }
  }
  if (highest > base) line.meta.reordered = true;
}

// Items reflected within their extent.
// Each of a line's items' embedding level: its character's; lineStart text
// the paragraph's, at either end; an added hyphen or tatweel the letter's
// before it; and, rule L1, spaces at the line's end the paragraph's, but
// at the paragraph's end not one set in a direction (characterDirection,
// set) or those before it: it stays as if it were a letter, so a space
// typed after a word stays with it, where the next word will go.
function lineLevels(line, { text, levels, set }, base, trailing) {
  const { items } = line;
  let visibleEnd = items.length;
  while (visibleEnd > 0 && items[visibleEnd - 1].isSpace) visibleEnd--;
  const added = (k) => k < line.lead || (k >= visibleEnd - (line.tail ?? 0) && k < visibleEnd);
  const level = items.map((item, k) => (item.char >= 0 ? levels[item.char] : added(k) ? base : null));
  level.forEach((value, k) => { if (value === null) level[k] = k > 0 ? level[k - 1] : base; });
  const ends = set?.size > 0 && items.some((item) => item.char === text.length - 1);
  for (let k = items.length - 1; k >= 0; k--) {
    const item = items[k];
    if (!(item.isSpace || (item.char >= 0 && trailing(text[item.char])))) break;
    if (ends && set.has(item.char)) break;
    level[k] = base;
  }
  return level;
}

// The order a line's items read in on the page (in its frame, mirrored for
// a right-to-left paragraph), rule L2: from the highest level down to one
// above the paragraph's, each run at that level or higher reversed. Null if
// nothing is.
function visualOrder(level, base) {
  const highest = Math.max(base, ...level);
  if (highest === base) return null;
  const order = level.map((_, k) => k);
  for (let at = highest; at > base; at--) {
    for (let v = 0; v < order.length; v++) {
      if (level[order[v]] < at) continue;
      let end = v;
      while (end + 1 < order.length && level[order[end + 1]] >= at) end++;
      for (let a = v, b = end; a < b; a++, b--) [order[a], order[b]] = [order[b], order[a]];
      v = end;
    }
  }
  return order;
}

// Solves a line in the order its items read on the page, so pins hold where
// the items end up: its items, expansions and item pins in that order,
// positions back to each item. An expansion holding items goes where they
// are; one between two items still side by side, between them; one between
// two that aren't, at a run's edge, beside the item with the lower level, on
// the run's side. Null if an expansion's items aren't side by side on the
// page, for solve() to solve it in logical order, reordered after.
function solveVisually(line, groups, options, { order, level }) {
  const at = new Array(order.length);
  order.forEach((k, v) => { at[k] = v; });
  const expansions = [];
  for (const e of line.expansions) {
    let after;
    if (e.count > 0) {
      const vs = [];
      for (let j = 1; j <= e.count; j++) vs.push(at[e.after + j]);
      const first = Math.min(...vs);
      if (Math.max(...vs) - first + 1 !== e.count) return null;
      after = first - 1;
    } else if (e.after < 0) {
      after = -1;
    } else if (e.after + 1 >= order.length) {
      after = at[e.after];
    } else {
      const [k, next] = [e.after, e.after + 1];
      if (Math.abs(at[k] - at[next]) === 1) {
        after = Math.min(at[k], at[next]);
      } else {
        const [low, high] = level[k] <= level[next] ? [k, next] : [next, k];
        after = at[high] > at[low] ? at[low] : at[low] - 1;
      }
    }
    expansions.push({ ...e, after });
  }
  const visualPins = groups.map((group) => group.map((pin) => (pin.at === "item" ? { ...pin, item: at[pin.item], logical: pin.item } : pin)));
  const solution = solve({ ...line, items: order.map((k) => line.items[k]), expansions }, visualPins, options);
  const back = ({ logical, ...pin }) => (pin.at === "item" ? { ...pin, item: logical } : pin);
  return {
    ...solution, xs: solution.xs && line.items.map((_, k) => solution.xs[at[k]]),
    kept: solution.kept.map(back), dropped: solution.dropped.map(back), visual: true,
  };
}

function reflect(items) {
  const width = (item) => item.drawnWidth ?? item.width;
  const a = Math.min(...items.map((item) => item.x));
  const b = Math.max(...items.map((item) => item.x + width(item)));
  for (const item of items) item.x = a + b - item.x - width(item);
}

// Runs (covering the text, from coverRuns) split where their font lacks a
// script run's characters, those given the first of fonts that has them all.
// A font without covers() is taken to have every character. Neighbours left
// with the same attributes are joined again.
function withFallbacks({ text, scripts }, runs, fonts) {
  if (fonts.length === 0) return runs;
  const out = [];
  for (const run of runs) {
    for (const script of scripts) {
      const start = Math.max(run.start, script.start);
      const end = Math.min(run.end, script.end);
      if (start >= end) continue;
      const piece = text.slice(start, end);
      const has = (font) => !font.covers || font.covers(piece);
      const font = has(run.font) ? run.font : fonts.find(has) ?? run.font;
      const last = out[out.length - 1];
      // Only with a neighbour alike in all else, noBreak too.
      if (last && last.end === start && sameShaping(last, { ...run, font }) && Boolean(last.noBreak) === Boolean(run.noBreak)) {
        last.end = end;
      } else {
        out.push({ ...run, start, end, font });
      }
    }
  }
  if (out.length === 0) return runs; // an empty paragraph keeps its one empty run
  return out;
}

// The frame flipped around axis, its centre: what was its right edge is its
// left. Wraps are still taken away where they are, so Wrap To's left and
// right keep meaning the physical sides; ctx.frame shows them flipped.
function mirrorFrame(frame, axis) {
  return {
    ...frame,
    wraps: (frame.wraps ?? []).map((wrap) => ({ ...wrap, points: wrap.points.map(([x, y]) => [axis - x, y]) })),
    side: { left: "right", right: "left" }[frame.side] ?? frame.side,
    getSpans: (top, bandHeight) => flipSpans(frame.getSpans(top, bandHeight), axis),
  };
}

// Spans flipped around axis, still in order from x0.
function flipSpans(spans, axis) {
  return spans.map(({ x0, x1 }) => ({ x0: axis - x1, x1: axis - x0 })).reverse();
}

// The cursor in the other direction's coordinates. The spans its row has
// left go first, so a paragraph in the other direction takes the same spans
// the next one in this direction would have.
function flipCursor(cursor, axis) {
  if (!cursor.spans) return cursor;
  return { ...cursor, spans: flipSpans(cursor.spans.slice(cursor.spanIndex), axis), spanIndex: 0 };
}

function flipSlot(slot, axis) {
  return { ...slot, spans: flipSpans(slot.spans, axis), spanIndex: Math.max(slot.spans.length - 1 - slot.spanIndex, 0) };
}

// A line set in flipped coordinates, flipped back: its items, span and pins.
function flipLine(line, axis) {
  for (const item of line.items) item.x = axis - item.x - (item.drawnWidth ?? item.width);
  line.span = { x0: axis - line.span.x1, x1: axis - line.span.x0 };
  for (const pin of line.pins) pin.x = axis - pin.x;
}

// The span less the paragraph's indents, the first line's too if first.
function indented(span, { left, right, firstLine }, first) {
  const x0 = span.x0 + left + (first ? firstLine : 0);
  return { x0, x1: Math.max(x0, span.x1 - right) };
}

// The height a line is asked for with: its ascent, for the story's first
// line and the top of the band, and its leading, the distance from the row
// before.
function heightOf(item) {
  return { ascent: item.ascent, leading: item.leading };
}

function taller(line, height) {
  return line.ascent > height.ascent + EPSILON || line.leading > height.leading + EPSILON;
}

// The single-line composer: one line at a time, the longest that fits or the
// one before it, whichever costs less. Returns the chosen tentative lines.
function composeSingleLines({ items, style, lineFrom, finish, start }) {
  const entries = [];
  let at = { i: 0, lineIndex: 0, lineState: Object.freeze({}), hyphens: 0, indent: null };
  let cursor = start;
  do {
    const entry = bestLine(lineFrom(at, cursor), style.tolerance);
    const lineState = finish(entry);
    entries.push(entry);
    cursor = afterSlot(entry.slot);
    at = {
      ...nextStart(entry.candidate),
      lineIndex: at.lineIndex + 1,
      lineState,
      hyphens: entry.candidate.kind === "hyphen" ? at.hyphens + 1 : 0,
      indent: entry.indent ?? at.indent,
    };
  } while (at.i < items.length);
  return entries;
}

function bestLine(setup, tolerance) {
  const { ends, guess, evaluate } = setup;
  const longest = longestFitting(ends, (n) => evaluate(ends[n]).fits, guess);
  if (longest < 0) return lineWithNoEndFitting(setup);
  const zoned = (n) => inZone(setup, n);
  // The longest allowed break, and the allowed one before it. A forbidden
  // break is still taken if no other fits.
  const allowedBelow = (n) => {
    while (n >= 0 && !(evaluate(ends[n]).fits && evaluate(ends[n]).allowed && !zoned(n))) n--;
    return n;
  };
  const best = allowedBelow(longest);
  if (best < 0) return evaluate(ends[longest]);
  const chosen = evaluate(ends[best]);
  const before = allowedBelow(best - 1);
  const previous = before >= 0 ? evaluate(ends[before]) : null;
  const total = (entry) => entry.cost + entry.penalty;
  // Pushing in first (cjk.adjust), a line that fits by shrinking is kept.
  const line = previous && !(setup.pushIn && chosen.shrunk) && below(total(previous), total(chosen)) ? previous : chosen;
  if (line.glue <= tolerance) return line;
  // Stretched too far: the next word may be broken, if that's allowed and better.
  const broken = longestInside(setup, longest);
  return broken?.allowed && total(broken) < total(line) ? broken : line;
}

// The hyphenation zone (style.hyphenation.zone): a word isn't hyphenated at
// ends[n] if the longest line before it that fits leaves less room than the
// zone, but some (ragged). Both composers, as InDesign's: its documentation
// says only the single-line composer has it, but its paragraph composer
// keeps it too, as a cost: there the hyphen's penalty counts twice
// (linesFrom; indesign-quirks.md).
function inZone({ ends, evaluate, zone }, n) {
  if (!(zone > 0) || ends[n].kind !== "hyphen") return false;
  let k = n - 1;
  while (k >= 0 && ends[k].kind === "hyphen") k--;
  if (k < 0) return false;
  const before = evaluate(ends[k]);
  return before.fits && before.unused > EPSILON && before.unused < zone;
}

// The longest line that fits ending inside the word after ends[k] (k -1: the
// line's first word), at an allowed break if there is one; null if none fits.
function longestInside({ inside, evaluate }, k) {
  const within = inside(k);
  if (within.ends.length === 0) return null;
  const longest = longestFitting(within.ends, (n) => evaluate(within.ends[n]).fits, within.guess);
  for (let n = longest; n >= 0; n--) {
    const entry = evaluate(within.ends[n]);
    if (entry.fits && entry.allowed) return entry;
  }
  return longest >= 0 ? evaluate(within.ends[longest]) : null;
}

// The line when its first word doesn't fit: broken inside the word, where
// the script allows (Hangul); failing that, anywhere between its clusters, as
// InDesign breaks a word wider than its column (lastResortBreaks); if not even
// its first cluster fits, the whole word, flagged as overflowing.
function lineWithNoEndFitting(setup) {
  const broken = longestInside(setup, -1);
  if (broken) return broken;
  const within = setup.anywhere();
  const longest = within.ends.length === 0 ? -1 : longestFitting(within.ends, (n) => setup.evaluate(within.ends[n]).fits, within.guess);
  for (let n = longest; n >= 0; n--) {
    const entry = setup.evaluate(within.ends[n]);
    if (entry.fits && entry.allowed) return entry;
  }
  if (longest >= 0) return setup.evaluate(within.ends[longest]);
  const overflow = setup.evaluate(setup.ends[0]);
  overflow.overflow = true;
  return overflow;
}

// The paragraph composer: Knuth and Plass's total-fit line breaking, as in
// TeX. Finds the breaks with the least total demerits over the paragraph.
// Nodes are breaks reached with a given line number, hyphen run, fitness,
// line state and row, since all of them change what the next line can be.
// When the rows are alike (rowsAlike, in compose) the line number and row
// change nothing, so nodes are only breaks, hyphen runs, fitness and line
// state, as TeX's, and the chosen lines are placed again at the end. If a
// hook turns out to read a line's number or baseline after all, it starts
// again without. Returns the chosen tentative lines, or null to fall back to
// the single-line composer.
function composeParagraph(composer, alike = composer.rowsAlike) {
  const { items, candidates, insideBreaks, lastResort, style, lineFrom, finish, start: cursor, stats } = composer;
  const { looseness, demerits: weights } = style.composerSettings;
  const margin = pruneMargin(weights);
  // Toward Fewer Hyphens, looser lines are tried (hyphenFactor).
  const tolerance = style.tolerance * (style.hyphenation.enabled ? Math.max(hyphenFactor(style.hyphenation.weight), 1) : 1);
  // With looseness, paragraphs of every line count are kept to the end:
  // nodes differ by their line number, and are pruned among those with the
  // same.
  const counts = looseness !== 0;
  const start = {
    i: 0, lineIndex: 0, lineState: NO_LINE_STATE, hyphens: 0, fitness: 1, cursor,
    demerits: 0, previous: null, entry: null, indent: null,
  };
  const nodes = new Map([[0, new Map([["", start]])]]); // position → key → node

  // Nodes that differ only in fitness, or in a hyphen run still under the
  // limit, get the same lines.
  const { limit } = style.hyphenation;
  const shared = new Map();
  const linesAt = (node) => {
    const blocked = limit > 0 && node.hyphens >= limit;
    const at = `${node.i}|${node.head?.[0].char ?? ""}|${node.indent}`;
    const key = alike ? `${at}|${blocked}|${keyOfState(node.lineState)}`
      : `${at}|${node.lineIndex}|${blocked}|${cursorKey(node.cursor)}|${keyOfState(node.lineState)}`;
    if (!shared.has(key)) {
      const setup = lineFrom(node, node.cursor);
      shared.set(key, linesFrom(setup, tolerance));
    }
    return shared.get(key);
  };

  const positions = [...new Set([0, ...candidates.map((c) => nextStart(c).i), ...insideBreaks.map((c) => c.end), ...lastResort.map((c) => c.end)])]
    .sort((a, b) => a - b);
  for (const position of positions) {
    if (position === items.length) break;
    // A hook read a line's number or baseline: rows aren't alike after all.
    if (alike && !composer.sharing()) return composeParagraph(composer, false);
    // Lines are shared only between nodes at one break, and nodes here are
    // reached from no later break: what's kept of them is on their paths.
    shared.clear();
    const here = [...(nodes.get(position)?.values() ?? [])];
    nodes.delete(position);
    const groups = new Map(); // line number (with looseness) → { worst, kept }
    for (const node of here) {
      const group = counts ? node.lineIndex : 0;
      if (!groups.has(group)) groups.set(group, []);
      groups.get(group).push(node.demerits);
    }
    for (const [group, list] of groups) {
      list.sort((a, b) => a - b);
      groups.set(group, { worst: Math.min(list[0] + margin, list[MAX_NODES - 1] ?? Infinity), kept: 0 });
    }
    for (const node of here) {
      const group = groups.get(counts ? node.lineIndex : 0);
      if (node.demerits > group.worst || group.kept++ >= MAX_NODES) continue; // ties at the limit: the first ones
      if (stats) stats.nodes++;
      for (const entry of linesAt(node)) {
        const lineState = finish(entry);
        const hyphen = entry.candidate.kind === "hyphen";
        const { fitness } = entry;
        let demerits = (weights.line + entry.cost) ** 2
          + Math.sign(entry.penalty) * entry.penalty ** 2 * (entry.zoned ? 2 : 1);
        if (hyphen && node.hyphens > 0) demerits += weights.doubleHyphen;
        if (entry.candidate.end === items.length && node.hyphens > 0) demerits += weights.finalHyphen;
        if (Math.abs(fitness - node.fitness) > 1) demerits += weights.adjacent;

        const next = {
          ...nextStart(entry.candidate),
          lineIndex: node.lineIndex + 1,
          lineState,
          hyphens: hyphen ? node.hyphens + 1 : 0,
          fitness,
          cursor: afterSlot(entry.slot),
          demerits: node.demerits + demerits,
          previous: node,
          entry,
          indent: entry.indent ?? node.indent,
        };
        const head = `${next.head?.[0].char ?? ""}|${next.indent}${counts ? `#${next.lineIndex}` : ""}`;
        const key = alike ? `${head}|${next.hyphens}|${fitness}|${keyOfState(lineState)}`
          : `${head}|${next.lineIndex}|${next.hyphens}|${fitness}|${cursorKey(next.cursor)}|${keyOfState(lineState)}`;
        if (!nodes.has(next.i)) nodes.set(next.i, new Map());
        const there = nodes.get(next.i);
        if (!there.has(key) || below(next.demerits, there.get(key).demerits)) there.set(key, next);
      }
    }
  }

  if (alike && !composer.sharing()) return composeParagraph(composer, false);
  let best = null;
  const ends = [...(nodes.get(items.length)?.values() ?? [])];
  for (const node of ends) {
    if (!best || below(node.demerits, best.demerits)) best = node;
  }
  if (!best) return null;
  // Looseness: the paragraph whose line count is nearest the best one's and
  // the looseness, then the fewest demerits, as TeX's.
  if (counts) {
    const target = best.lineIndex + looseness;
    const nearest = Math.min(...ends.map((node) => Math.abs(node.lineIndex - target)));
    best = null;
    for (const node of ends) {
      if (Math.abs(node.lineIndex - target) !== nearest) continue;
      if (!best || below(node.demerits, best.demerits)) best = node;
    }
  }
  const entries = [];
  for (let node = best; node.entry; node = node.previous) entries.unshift(node.entry);
  return alike ? placedAgain(composer, entries) ?? composeParagraph(composer, false) : entries;
}

// The lines a paragraph composer with merged nodes chose, each evaluated
// again after the one before it, at its own line number and row, as they
// were found from other nodes' rows. Null if one comes out different, which
// rows alike rule out.
function placedAgain({ lineFrom, finish, start }, chosen) {
  const entries = [];
  let at = { i: 0, lineIndex: 0, lineState: NO_LINE_STATE, hyphens: 0, indent: null };
  let cursor = start;
  for (const was of chosen) {
    const entry = lineFrom(at, cursor).evaluate(was.candidate);
    if (entry.cost !== was.cost || entry.penalty !== was.penalty || entry.fits !== was.fits) return null;
    if (was.overflow) entry.overflow = true;
    entries.push(entry);
    cursor = afterSlot(entry.slot);
    at = {
      ...nextStart(entry.candidate), lineIndex: at.lineIndex + 1, lineState: finish(entry),
      hyphens: entry.candidate.kind === "hyphen" ? at.hyphens + 1 : 0, indent: entry.indent ?? at.indent,
    };
  }
  return entries;
}

// The tentative lines the paragraph composer considers from one break: the
// longest that fits and up to SHORTER_LINES shorter ones, those with a cost
// within tolerance (TeX's \tolerance) at an allowed break. Forbidden breaks
// don't count toward them, so a modifier that forbids every break near the
// span's width (a limit on characters) gets the allowed ones before. A hyphen
// the hyphenation zone rules out (inZone) isn't ruled out here, but marked
// zoned: its penalty counts twice in its demerits, as Adobe's Paragraph
// Composer weighs it (tests/break-probe.mjs). If none
// is within tolerance, all of them, as in TeX's final pass; if every break is
// forbidden, the longest; if none fits, lineWithNoEndFitting's. A line that
// dropped pins (semi-justify's ragged lines) isn't one if a longer allowed
// line costs no more: dropping pins is for when longer lines are worse, as a
// one-word line can be beside a justified line stretched far, not for cutting
// a line short, with room for more words, so that fewer lines are ragged.
// With setup.pushIn (cjk.adjust), a longest line that fits by shrinking is
// the only one: nothing is pushed out to the next line. bestLine does the
// same.
function linesFrom(setup, tolerance) {
  const { ends, guess, evaluate } = setup;
  const longest = longestFitting(ends, (n) => evaluate(ends[n]).fits, guess);
  if (longest < 0) return [lineWithNoEndFitting(setup)];
  const accepted = [];
  const fitting = [];
  for (let n = longest, allowed = 0; n >= 0 && allowed <= SHORTER_LINES; n--) {
    const entry = evaluate(ends[n]);
    if (!entry.fits) break;
    if (!entry.allowed) continue;
    allowed++;
    if (setup.pushIn && allowed === 1 && entry.shrunk) return [entry];
    const { cost } = entry;
    if (entry.dropped && fitting.some((longer) => longer.cost <= cost)) continue;
    const line = inZone(setup, n) ? { ...entry, zoned: true } : entry;
    fitting.push(line);
    if (cost <= tolerance) accepted.push(line);
    else if (accepted.length > 0) break; // shorter lines only get looser
  }
  if (accepted.length > 0) return accepted;
  // Every line stretched too far: the next word may be broken, where that's
  // allowed. The stretched lines stay, for when a later line can't be set
  // without them (Avoid runts' last line). A ragged line's cost is over the
  // tolerance for its unused room, which this can't help.
  if (fitting.every((entry) => entry.glue > tolerance)) {
    const broken = longestInside(setup, longest);
    if (broken?.allowed) fitting.push(broken);
  }
  return fitting.length > 0 ? fitting : [evaluate(ends[longest])];
}

// Where a line goes, after cursor, if it is `height` tall: { ascent,
// leading }. Slots are usable spans in reading order: left to right along a
// row, then the next row. A row's baseline is one leading below the row
// before; the story's first row sits at the line's ascent below the frame's
// top. Its spans are asked for across the band from the line's top, one
// leading tall, and later lines on the row take its other spans at the same
// baseline. A row with no usable span is skipped. A cursor is where the line
// before went: its row's baseline (null at the story's start) and spans, and
// the next span's index; fixed when a firstBaseline hook chose its baseline,
// whose spans are then asked for with the line's height.
// Returns { baseline, span, spanIndex, spans }.
function placeLine(frame, cursor, { ascent, leading }, style) {
  let { baseline, spans, spanIndex } = cursor;
  if (cursor.fixed) {
    spans = usableSpans(frame, frame.getSpans(baseline - ascent, leading), style);
  } else if (baseline === null || !spans || spanIndex >= spans.length) {
    baseline = baseline === null ? frame.y + ascent : baseline + leading;
    spans = null;
    spanIndex = 0;
  }
  for (let rows = 0; ; rows++) {
    spans ??= usableSpans(frame, frame.getSpans(baseline - ascent, leading), style);
    if (spanIndex < spans.length) return { baseline, span: spans[spanIndex], spanIndex, spans };
    if (rows >= 10000) {
      // A frame that never has room: give up and use its full width.
      return { baseline, span: { x0: frame.x, x1: frame.x + frame.width }, spanIndex: 0, spans: [] };
    }
    baseline += leading;
    spanIndex = 0;
    spans = null;
  }
}

// Whether a line at this baseline goes past the frame's end.
function oversetAt(baseline, line, frame) {
  return baseline + line.descent > frame.y + frame.height;
}

// The cursor after a line set in slot.
function afterSlot(slot) {
  return { baseline: slot.baseline, spans: slot.spans, spanIndex: slot.spanIndex + 1, fixed: false };
}

// A line state as a key, worked out once for each: line states are frozen
// and passed on as they are.
const stateKeys = new WeakMap();
function keyOfState(state) {
  let key = stateKeys.get(state);
  if (key === undefined) {
    key = JSON.stringify(state);
    stateKeys.set(state, key);
  }
  return key;
}

// The index of the first candidate that ends after item i (candidates are
// in order).
function firstAfter(candidates, i) {
  let low = 0;
  let high = candidates.length;
  while (low < high) {
    const mid = (low + high) >> 1;
    if (candidates[mid].end > i) high = mid;
    else low = mid + 1;
  }
  return low;
}

// Where the line after a candidate starts: item i, after head, the rest of
// a ligature broken inside (breakCandidates' splitLigature), if any.
function nextStart(candidate) {
  return candidate.post ? { i: candidate.resume, head: candidate.post } : { i: candidate.end, head: null };
}

function cursorKey(cursor) {
  return `${cursor.baseline}|${cursor.spanIndex}|${cursor.fixed}`;
}

function usableSpans(frame, spans, style) {
  const min = MIN_SPAN_EMS * style.fontSize;
  return spans.filter((span) => span.x1 - span.x0 >= Math.min(min, frame.width) - EPSILON);
}

// A frame: a rectangle, with optional text wrap. wraps are objects the text
// flows around, each { points: [[x, y], …], offset }, a polygon in frame
// coordinates (rectangle() and ellipse() make them) and the gap to keep from
// it. side, as InDesign's Wrap To: "both" (text on both sides, each span its
// own line), "largest" (only the widest span), "left" or "right" (only that
// side of each object).
// Frames createFrame made: their spans come from their geometry alone, so a
// paragraph's key in the cache can hold that rather than the frame.
const madeFrames = new WeakSet();

export function createFrame(x, y, width, height, { wraps = [], side = "both" } = {}) {
  const frame = {
    x, y, width, height, wraps, side,
    // Every row has the same spans: the paragraph composer may then merge
    // nodes on different rows (composeParagraph).
    uniform: wraps.length === 0,
    // The spans free of wrap objects across the band [top, top + bandHeight],
    // left to right.
    getSpans(top, bandHeight) {
      let spans = [{ x0: x, x1: x + width }];
      for (const wrap of wraps) {
        const offset = wrap.offset ?? 0;
        const extent = bandExtent(wrap.points, top - offset, top + bandHeight + offset);
        if (!extent) continue;
        const left = extent.min - offset;
        const right = extent.max + offset;
        if (side === "left") spans = subtract(spans, left, x + width);
        else if (side === "right") spans = subtract(spans, x, right);
        else spans = subtract(spans, left, right);
      }
      if (side === "largest" && spans.length > 1) {
        spans = [spans.reduce((best, span) => (span.x1 - span.x0 > best.x1 - best.x0 + EPSILON ? span : best))];
      }
      return spans;
    },
  };
  madeFrames.add(frame);
  return frame;
}

export function rectangle(x, y, width, height) {
  return [[x, y], [x + width, y], [x + width, y + height], [x, y + height]];
}

export function ellipse(cx, cy, rx, ry, sides = 64) {
  return Array.from({ length: sides }, (_, k) => {
    const angle = (2 * Math.PI * k) / sides;
    return [cx + rx * Math.cos(angle), cy + ry * Math.sin(angle)];
  });
}

// The horizontal extent of a polygon within the band y0..y1: { min, max }, or
// null if it doesn't reach into the band. The whole band counts, not just the
// baseline, so ascenders and descenders keep clear too.
function bandExtent(points, y0, y1) {
  let min = Infinity;
  let max = -Infinity;
  points.forEach(([ax, ay], k) => {
    const [bx, by] = points[(k + 1) % points.length];
    const low = Math.max(Math.min(ay, by), y0);
    const high = Math.min(Math.max(ay, by), y1);
    if (low > high) return;
    const xAt = (yy) => (ay === by ? null : ax + ((yy - ay) * (bx - ax)) / (by - ay));
    const xs = ay === by ? [ax, bx] : [xAt(low), xAt(high)];
    for (const value of xs) {
      min = Math.min(min, value);
      max = Math.max(max, value);
    }
  });
  return min <= max ? { min, max } : null;
}

function subtract(spans, left, right) {
  const out = [];
  for (const span of spans) {
    if (right <= span.x0 || left >= span.x1) {
      out.push(span);
      continue;
    }
    if (left > span.x0) out.push({ x0: span.x0, x1: left });
    if (right < span.x1) out.push({ x0: right, x1: span.x1 });
  }
  return out;
}

export function paramDefaults(declaration = {}) {
  const params = {};
  for (const [key, spec] of Object.entries(declaration)) params[key] = spec.default;
  return params;
}

function resolveStack(uses = [], modifiers) {
  return uses
    .filter((use) => use.enabled)
    .map((use) => {
      const modifier = modifiers[use.id];
      if (!modifier) throw new Error(`Unknown modifier "${use.id}"`);
      return { modifier, params: { ...paramDefaults(modifier.params), ...use.params } };
    });
}

// The modifiers a paragraph's runs carry, as a character style gives them
// (run.modifiers, each { id, params, enabled }): one in the stack for each
// modifier and set of params, after the style's, in the order first met,
// with params.ranges the { start, end } of the text that carries it, in
// order, touching ones joined. A modifier that reads params.ranges works on
// that text alone; one that doesn't, on the whole paragraph.
function rangedStack(runs = [], length, modifiers) {
  const uses = new Map();
  for (const run of runs ?? []) {
    const start = Math.max(run.start ?? 0, 0);
    const end = Math.min(run.end ?? length, length);
    if (end <= start) continue;
    for (const use of run.modifiers ?? []) {
      if (use.enabled === false) continue;
      const modifier = modifiers[use.id];
      if (!modifier) throw new Error(`Unknown modifier "${use.id}"`);
      const { ranges, ...params } = { ...paramDefaults(modifier.params), ...use.params };
      const key = `${use.id}\n${JSON.stringify(params)}`;
      if (!uses.has(key)) uses.set(key, { modifier, params, ranges: [] });
      uses.get(key).ranges.push({ start, end });
    }
  }
  return [...uses.values()].map(({ modifier, params, ranges }) => ({ modifier, params: { ...params, ranges: joinRanges(ranges) } }));
}

function joinRanges(ranges) {
  const out = [];
  for (const range of [...ranges].sort((a, b) => a.start - b.start)) {
    const last = out[out.length - 1];
    if (last && range.start <= last.end) last.end = Math.max(last.end, range.end);
    else out.push({ ...range });
  }
  return out;
}

function callEach(stack, name, call) {
  for (const { modifier, params } of stack) {
    if (modifier[name]) call(modifier[name].bind(modifier), params);
  }
}

// Natural widths of the paragraph's items, with spaces, letter spacing and
// glyph scaling at their desired values, as prefix sums. between(start,
// candidate) is the natural width of a line from start to the candidate,
// trailing spaces excluded and a hyphen included. It ignores spaces at the
// very start of a paragraph and letters within one cluster, so it's only used
// as a guess.
function naturalWidths(items, style, spaceWidth) {
  const words = style.wordSpacing.desired;
  const glyphs = style.glyphScaling.desired;
  const letters = style.letterSpacing.desired;
  const prefix = [0];
  const visibleEnd = [0]; // one past the last non-space item before each index
  items.forEach((item, k) => {
    const width = item.isSpace ? item.width * words
      : item.kind === "box" ? item.width // no glyph scaling or letter spacing
      : item.width * glyphs + letters * spaceWidth(item);
    prefix.push(prefix[k] + width);
    visibleEnd.push(item.isSpace ? visibleEnd[k] : k + 1);
  });
  return widthsBetween(prefix, visibleEnd);
}

// Kept in the cache, so made outside naturalWidths: a closure made there
// would share its scope with spaceWidth's, and keep the compose that made
// it alive.
function widthsBetween(prefix, visibleEnd) {
  return {
    between: (start, { end, pre }) => prefix[Math.max(visibleEnd[end], start)] - prefix[start]
      + pre.reduce((sum, item) => sum + item.width, 0),
  };
}

// Index of the last candidate whose natural width is at most `width`, or 0.
function guessIndex(ends, widthOf, width) {
  let low = 0;
  let high = ends.length - 1;
  let guess = 0;
  while (low <= high) {
    const mid = (low + high) >> 1;
    if (widthOf(ends[mid]) <= width) {
      guess = mid;
      low = mid + 1;
    } else {
      high = mid - 1;
    }
  }
  return guess;
}

// Walks from the guess to the last index that fits before the fit result
// changes, assuming fit is monotonic in line length. -1 if none fits.
function longestFitting(ends, fits, guess) {
  if (fits(guess)) {
    let n = guess;
    while (n + 1 < ends.length && fits(n + 1)) n++;
    return n;
  }
  for (let n = guess - 1; n >= 0; n--) {
    if (fits(n)) return n;
  }
  return -1;
}

// The width axis settings for a paragraph, kept inside the font's own range,
// or null if they're off or the font has no width axis.
function widthAxisOf(style) {
  const settings = { ...DEFAULT_WIDTH_AXIS, ...style.widthAxis };
  const axis = style.font.axes?.wdth;
  if (!settings.enabled || !axis) return null;
  const clamp = (value, fallback) => Math.min(Math.max(value ?? fallback, axis.min), axis.max);
  const desired = clamp(settings.desired, axis.default);
  return {
    min: Math.min(clamp(settings.min, axis.min), desired),
    desired,
    max: Math.max(clamp(settings.max, axis.max), desired),
  };
}

// Shapes text at the desired width axis value. If the axis may vary, also at
// its minimum and maximum, and gives each item a widthRange: its width at
// those two ends. That needs the same glyphs at every width; if they differ,
// the items get no range and the axis stays at desired. The axis applies
// only to text in the paragraph's own font (withAxis), and not to a run that
// sets its own width (its variations' wdth), which is shaped at its axis
// values, as the font has them.
function shapeAt(segment, style, shape, withAxis = true) {
  const own = variationsFor(segment.style.font, segment.style.variations);
  const axis = withAxis && own?.wdth === undefined ? style.widthAxis : null;
  const at = (wdth) => (wdth === undefined ? own : { ...own, wdth });
  const items = shape(segment, at(axis?.desired));
  if (axis && (axis.min < axis.desired || axis.max > axis.desired)) {
    const narrow = shape(segment, at(axis.min));
    const wide = shape(segment, at(axis.max));
    const same = (other) => other.length === items.length && other.every((item, k) => item.gid === items[k].gid);
    if (same(narrow) && same(wide)) {
      items.forEach((item, k) => { item.widthRange = { min: narrow[k].width, max: wide[k].width }; });
    }
  }
  return items;
}

// The paragraph's runs, covering its text in order, each with its font, size
// and leading in points: paragraph.runs over the style.
export function runsOf(paragraph, style) {
  return coverRuns(paragraph.text, paragraph.runs, style).map((run) => resolveRun(run, style));
}

const DIRECTIONS = ["ltr", "rtl"];

// The ranges of text whose runs have a characterDirection, as bidi.levels
// takes them: [{ start, end, direction }], in order. Overlapping runs are
// cut back, later ones winning, as coverRuns has them.
function forcedDirections(text, given = []) {
  const owner = new Array(text.length).fill(null);
  for (const run of given ?? []) {
    const direction = DIRECTIONS.includes(run.characterDirection) ? run.characterDirection : null;
    for (let k = Math.max(run.start ?? 0, 0); k < Math.min(run.end ?? text.length, text.length); k++) owner[k] = direction;
  }
  const ranges = [];
  for (let k = 0; k < text.length; k++) {
    if (!owner[k]) continue;
    const last = ranges[ranges.length - 1];
    if (last && last.end === k && last.direction === owner[k]) last.end = k + 1;
    else ranges.push({ start: k, end: k + 1, direction: owner[k] });
  }
  return ranges;
}

// Runs covering text in order, each with its font, size and leading ("auto"
// left as it is), its character attributes (charAttributesOf), and noBreak
// if it has it: the style fills in what a run leaves out and the text
// between runs. Overlapping runs are cut back, later ones winning; an empty
// paragraph has one empty run.
function coverRuns(text, given = [], style) {
  const attributes = (run = {}) => ({
    font: fontNamed(run.font, style) ?? style.font,
    fontSize: run.fontSize ?? style.fontSize,
    leading: run.leading ?? style.leading,
    features: featureList([...(style.features ?? []), ...(run.features ?? [])]),
    variations: variationsOf(run.variations),
    ...charAttributesOf(run, style),
    ...(run.noBreak ? { noBreak: true } : {}),
    ...(run.noHyphenation ? { noHyphenation: true } : {}),
    ...(DIRECTIONS.includes(run.characterDirection) ? { characterDirection: run.characterDirection } : {}),
    ...(run.warichu ? { warichu: warichuOf(run.warichu) } : {}),
    ...(rubyOf(run.ruby) ? { ruby: rubyOf(run.ruby) } : {}),
  });
  // Each character's run, by its index in given; -1 for the style.
  const owner = new Array(text.length).fill(-1);
  given.forEach((run, r) => {
    for (let k = Math.max(run.start ?? 0, 0); k < Math.min(run.end ?? text.length, text.length); k++) owner[k] = r;
  });
  // Neighbors with the same attributes are one run, so they're shaped together.
  const runs = [];
  for (let k = 0; k < text.length;) {
    let end = k + 1;
    while (end < text.length && owner[end] === owner[k]) end++;
    const run = { start: k, end, ...attributes(given[owner[k]]) };
    const last = runs[runs.length - 1];
    if (last && sameShaping(last, run) && Boolean(last.noBreak) === Boolean(run.noBreak)
      && Boolean(last.noHyphenation) === Boolean(run.noHyphenation)
      && last.characterDirection === run.characterDirection) last.end = end;
    else runs.push(run);
    k = end;
  }
  if (runs.length === 0) runs.push({ start: 0, end: 0, ...attributes() });
  return runs;
}

// Whether two runs are shaped alike: all but noBreak the same.
function sameShaping(a, b) {
  return a.font === b.font && a.fontSize === b.fontSize && a.leading === b.leading
    && a.features.join() === b.features.join() && JSON.stringify(a.variations) === JSON.stringify(b.variations)
    && CHAR_ATTRIBUTES.every((key) => a[key] === b[key]) && JSON.stringify(a.warichu ?? null) === JSON.stringify(b.warichu ?? null)
    && rubyKey(a.ruby) === rubyKey(b.ruby);
}

// A font given by name, a key of the style's fonts (ParagraphStyle's), or
// as itself; null for one it hasn't.
function fontNamed(font, style) {
  if (typeof font === "string") return style.fonts?.[font] ?? null;
  return font ?? null;
}

// The character attributes a run may have besides its font, size, leading,
// features and variations, as InDesign's Character panel's, each its
// style's if it leaves it out (ParagraphStyle has them too):
//   tracking         thousandths of an em of the glyph's size, added after
//                    each character, before letter spacing; default 0
//   horizontalScale  a fraction of each glyph's width, its advance and its
//                    drawing; default 1, glyph scaling multiplying it
//   glyphShift       thousandths of an em of the glyph's size: its glyphs
//                    drawn that much further right in their advance (dx),
//                    its width and where it is as they were; default 0 (as
//                    Monospace centers a character in its cell, tracking
//                    the rest of it after)
//   language         BCP 47, for the shaper's letterforms and hyphenation
//                    (options.hyphenate's language); default the style's
//   allCaps          set as its capitals (String.toLocaleUpperCase in its
//                    language), which may be longer (ß is SS): every item
//                    keeps char on the text as it is
//   position         "superscript" or "subscript": the font's sups or subs
//                    glyphs if it has them for every letter, else set at
//                    POSITIONS' size and raised or lowered by its position
//   baselineShift    points up (down if negative), in each glyph's dy, so
//                    what reads its position follows; the line's height
//                    doesn't change, as in InDesign
//   smallCaps        "small" (its lowercase letters as small capitals) or
//                    "all" (all its letters): the font's own, its smcp (and
//                    c2sc) feature, if it has it, else faux; "faux" or
//                    "faux-all": always faux, its capitals at SMALL_CAPS of
//                    its size, as InDesign's Small Caps sets them without
//                    the font's
// Besides these, a run may have noBreak, noHyphenation (no break at a
// hyphenation point in it, as InDesign's [No Language] has),
// characterDirection ("ltr" or "rtl": its characters with no direction of
// their own, spaces and punctuation, are set as if they had that one;
// letters and digits keep theirs; bidi.js's forced), warichu (warichuOf)
// and ruby (rubyOf).
const CHAR_ATTRIBUTES = ["tracking", "glyphShift", "horizontalScale", "language", "allCaps", "position", "baselineShift", "smallCaps"];

// Small capitals made of capitals, without the font's own: a fraction of
// the text's size, InDesign's default (Preferences, Advanced Type).
export const SMALL_CAPS = 0.7;
const SMALL_CAPS_KINDS = ["small", "all", "faux", "faux-all"];

// Warichu: a run's text set in lines of its own, smaller, stacked inside
// the line, as Japanese sets an aside, for text in any script. Its
// settings, each its default if left out: lines (1 to 4; one is smaller
// text in the middle of the line's em); size, a fraction of the text's;
// gap, points between its lines; align, how its lines sit in the width
// the longest takes ("justify", all but the last spread to it; "full",
// all; "start", "center" or "end"); minBefore and minAfter, the fewest
// characters of it before and after a line break inside it;
// brackets, whether opening brackets or quotation marks at its start and
// closing ones at its end are as tall as its lines together, in the middle
// of the text's em, outside them, as Japanese sets warichu's parentheses;
// paddingStart and paddingEnd, points of room at its start and end, inside
// its brackets.
export const WARICHU = {
  lines: 2, size: 0.5, gap: 0, align: "justify", minBefore: 2, minAfter: 2, brackets: true, paddingStart: 0, paddingEnd: 0,
};
const WARICHU_ALIGN = ["justify", "full", "start", "center", "end"];

export function warichuOf(given) {
  const value = { ...WARICHU, ...(typeof given === "object" && given ? given : {}) };
  const whole = (v, min, max, fallback) => (Number.isFinite(Number(v)) ? Math.min(Math.max(Math.round(Number(v)), min), max) : fallback);
  return {
    lines: whole(value.lines, 1, 4, WARICHU.lines),
    size: Number(value.size) > 0 ? Math.min(Number(value.size), 1) : WARICHU.size,
    gap: Number.isFinite(Number(value.gap)) ? Number(value.gap) : WARICHU.gap,
    align: WARICHU_ALIGN.includes(value.align) ? value.align : WARICHU.align,
    minBefore: whole(value.minBefore, 1, 99, WARICHU.minBefore),
    minAfter: whole(value.minAfter, 1, 99, WARICHU.minAfter),
    brackets: value.brackets !== false,
    paddingStart: Number.isFinite(Number(value.paddingStart)) ? Math.max(Number(value.paddingStart), 0) : 0,
    paddingEnd: Number.isFinite(Number(value.paddingEnd)) ? Math.max(Number(value.paddingEnd), 0) : 0,
  };
}

// Ruby: a reading or gloss set over (or under) a run's text, its base,
// smaller, as Japanese sets furigana, for text in any script. Its
// settings, each its default if left out: text, the ruby's (none, or only
// spaces: no ruby); kind, "group", one ruby over the whole base, never
// broken across lines, or "mono", a reading for each of its characters
// (grapheme clusters, not spaces), the readings parted by spaces in text,
// a line free to break between them (as group ruby, if the readings and
// characters don't match in number); position, "over" or "under"; size, a
// fraction of the base's; gap, points between the base's ascent (descent,
// under) and the ruby; align, how the ruby sits over a wider base:
// "center", "start", "end", "1-2-1" (spread across it with half a share at
// each end, JIS X 4051's 1:2:1), "1-1-1" (equal spaces between its
// characters and at its ends) or "justify" (its ends at the base's);
// spread, how a base narrower than its ruby is spaced to its width:
// "1-2-1", "1-1-1", "justify", "sides" (its characters kept together, the
// room at its ends) or "none" (the ruby wider than it, over the text
// beside it); overhang, how far the ruby may reach over kana beside the
// base (hiragana, katakana, the long vowel mark: JLReq 3.3), so the base
// is spaced less: "none", "ruby" (one of the ruby's characters, its em),
// "ruby-half", "base" (one of the base's), "base-half" or "any" (as far as
// the kana goes); tracking, the ruby's, in thousandths of an em; font, its
// own (a Font, or a name in the paragraph style's fonts), else its base's,
// and if that lacks its characters, the first of the base's and the
// fallback fonts that has them; variations, its axis values (its base's,
// without a font of its own); features, OpenType features added to its
// base's; allCaps, smallCaps, horizontalScale and language, as a run's
// (its own, not its base's; language, else its base's); paint, how the
// ruby is drawn (render.js's Paint), else as its base. The line makes
// room for the ruby as for any taller text.
export const RUBY = {
  text: "", kind: "group", position: "over", size: 0.5, gap: 0, align: "center", spread: "1-2-1", overhang: "ruby",
  tracking: 0, font: null, variations: null, features: [], allCaps: false, smallCaps: null, horizontalScale: 1, language: null,
  paint: null,
};
const RUBY_KINDS = ["group", "mono"];
const RUBY_POSITIONS = ["over", "under"];
const RUBY_ALIGN = ["center", "start", "end", "1-2-1", "1-1-1", "justify"];
const RUBY_SPREAD = ["1-2-1", "1-1-1", "justify", "sides", "none"];
const RUBY_OVERHANG = ["none", "ruby", "ruby-half", "base", "base-half", "any"];

// A run's ruby, its settings checked (RUBY), or null for none.
export function rubyOf(given) {
  if (!given || typeof given !== "object") return null;
  const value = { ...RUBY, ...given };
  const text = typeof value.text === "string" ? value.text : "";
  if (!/\S/u.test(text)) return null;
  const one = (list, key) => (list.includes(value[key]) ? value[key] : RUBY[key]);
  return {
    text,
    kind: one(RUBY_KINDS, "kind"),
    position: one(RUBY_POSITIONS, "position"),
    size: Number(value.size) > 0 ? Math.min(Number(value.size), 4) : RUBY.size,
    gap: Number.isFinite(Number(value.gap)) ? Number(value.gap) : RUBY.gap,
    align: one(RUBY_ALIGN, "align"),
    spread: one(RUBY_SPREAD, "spread"),
    overhang: one(RUBY_OVERHANG, "overhang"),
    tracking: Number.isFinite(Number(value.tracking)) ? Number(value.tracking) : 0,
    font: typeof value.font === "string" || (value.font && typeof value.font === "object") ? value.font : null,
    variations: variationsOf(value.variations),
    features: featureList(value.features),
    allCaps: value.allCaps === true,
    smallCaps: SMALL_CAPS_KINDS.includes(value.smallCaps) ? value.smallCaps : null,
    horizontalScale: Number(value.horizontalScale) > 0 ? Number(value.horizontalScale) : 1,
    language: typeof value.language === "string" && value.language !== "" ? value.language : null,
    paint: value.paint && typeof value.paint === "object" ? value.paint : null,
  };
}

// A ruby as a string, for telling rubies apart: a Font in it by its id
// (id(font), a cache's) or name.
function rubyKey(ruby, id = (font) => font.name ?? "") {
  return JSON.stringify(ruby ?? null, (key, value) => (key === "font" && value && typeof value === "object" ? `#${id(value)}` : value));
}

// Superscript and subscript set without the font's own glyphs, as InDesign's
// defaults (Preferences, Advanced Type): size as a fraction of the text's,
// and position, a fraction of it up for superscript, down for subscript.
export const POSITIONS = {
  superscript: { feature: "sups", size: 0.583, position: 0.333 },
  subscript: { feature: "subs", size: 0.583, position: -0.333 },
};

// A run's character attributes (CHAR_ATTRIBUTES): its own, else the style's,
// else the defaults.
function charAttributesOf(run, style) {
  const pick = (key) => run[key] ?? style[key];
  const tracking = Number(pick("tracking"));
  const glyphShift = Number(pick("glyphShift"));
  const scale = Number(pick("horizontalScale"));
  const shift = Number(pick("baselineShift"));
  const language = pick("language");
  const position = pick("position");
  const smallCaps = pick("smallCaps");
  return {
    tracking: Number.isFinite(tracking) ? tracking : 0,
    glyphShift: Number.isFinite(glyphShift) ? glyphShift : 0,
    horizontalScale: scale > 0 ? scale : 1,
    language: typeof language === "string" && language !== "" ? language : undefined,
    allCaps: Boolean(pick("allCaps")),
    position: POSITIONS[position] ? position : null,
    baselineShift: Number.isFinite(shift) ? shift : 0,
    smallCaps: SMALL_CAPS_KINDS.includes(smallCaps) ? smallCaps : null,
  };
}

// A run's attributes for shaping text in it: its font, size, features,
// variations and character attributes.
function shapingStyleOf(paragraphStyle, run) {
  const style = { ...paragraphStyle, font: run.font, fontSize: run.fontSize, features: run.features, variations: run.variations };
  for (const key of CHAR_ATTRIBUTES) style[key] = run[key];
  return style;
}

// Runs as they're shaped: neighbors shaped alike are one, without noBreak.
function shapingRuns(runs) {
  const out = [];
  for (const { noBreak, noHyphenation, characterDirection, ...run } of runs) {
    const last = out[out.length - 1];
    if (last && last.end === run.start && sameShaping(last, run)) last.end = run.end;
    else out.push({ ...run });
  }
  return out;
}

// OpenType features as HarfBuzz writes them ("smcp", "-kern", "salt=2"),
// each tag once, the last one given winning, so a run's override the
// paragraph's. What isn't one is left out.
export function featureList(list) {
  const byTag = new Map();
  for (const feature of Array.isArray(list) ? list : []) {
    const match = /^([+-]?)([A-Za-z0-9 ]{4})(=\d+)?$/u.exec(String(feature).trim());
    if (!match) continue;
    byTag.delete(match[2]);
    byTag.set(match[2], `${match[1] === "+" ? "" : match[1]}${match[2]}${match[3] ?? ""}`);
  }
  return [...byTag.values()];
}

// A run's variable font axis values ({ wdth: 85 }), the finite ones, by tag
// in order; null if none.
function variationsOf(variations) {
  if (!variations || typeof variations !== "object") return null;
  const entries = Object.entries(variations).filter(([tag, value]) => /^[A-Za-z0-9 ]{4}$/u.test(tag) && Number.isFinite(value)).sort();
  return entries.length > 0 ? Object.fromEntries(entries) : null;
}

// Those of a run's axis values the font has, within its range; undefined if
// none.
function variationsFor(font, variations) {
  if (!variations || !font.axes) return undefined;
  const out = {};
  for (const [tag, value] of Object.entries(variations)) {
    const axis = font.axes[tag];
    if (axis) out[tag] = Math.min(Math.max(value, axis.min), axis.max);
  }
  return Object.keys(out).length > 0 ? out : undefined;
}

function resolveRun(run, style) {
  return { ...run, leading: leadingOf(run.leading, run.fontSize, autoLeadingOf(style)) };
}

// Leading in points: a number, or "auto", autoLeading of the size.
export function leadingOf(leading, fontSize, autoLeading = AUTO_LEADING) {
  return leading === "auto" ? autoLeading * fontSize : leading;
}

// A paragraph style's auto leading, a fraction of the size: its
// autoLeading if that's a number above 0, else AUTO_LEADING.
export function autoLeadingOf(style) {
  const value = style?.autoLeading;
  return typeof value === "number" && value > 0 ? value : AUTO_LEADING;
}

// An anchored object's character, as InDesign's: the object is set where it is.
export const OBJECT_CHARACTER = "\uFFFC";

// text[start, end) in one run's font and size (runStyle), from info (see
// textInfo): a segment for each script run and bidi level, shaped in its
// script and direction, with the text around it as context, so letters join
// across the segment's ends. Items are in logical order, char an index into
// text, each with its script.
// Scripts set solid, each letter its em (JLReq 3.1.1): Chinese and Japanese.
const SOLID_SCRIPTS = new Set(["Hani", "Hira", "Kana"]);

//
// The run's character attributes (CHAR_ATTRIBUTES) are applied here, so
// text shaped anywhere in a run (its hyphen, a word's piece before one) is
// as the run's: in all caps the text is uppercased and its items' chars
// mapped back to the text as it is; a superscript or subscript is the
// font's glyphs or set smaller (positionedAt); then each glyph scaled
// horizontally, tracked after its cluster's last item, shifted and raised.
function shapeSpan(info, start, end, runStyle, style, shape, withAxis) {
  if (end <= start) return [];
  const cased = runStyle.allCaps ? casedInfo(info, start, end, runStyle.language ?? style.language) : null;
  const items = cased
    ? shapeSegments(cased.info, cased.at[start], cased.at[end], runStyle, style, shape, withAxis)
      .map((item) => ({ ...item, char: cased.source[item.char] }))
    : shapeSegments(info, start, end, runStyle, style, shape, withAxis);
  const scale = runStyle.horizontalScale ?? 1;
  const tracking = (runStyle.tracking ?? 0) / 1000;
  const shift = runStyle.baselineShift ?? 0;
  const glyphShift = (runStyle.glyphShift ?? 0) / 1000;
  if (scale === 1 && tracking === 0 && shift === 0 && glyphShift === 0) return items;
  return items.map((item, k) => {
    const out = { ...item };
    let added = 0;
    if (scale !== 1) {
      out.width = item.width * scale;
      out.scaleX = (item.scaleX ?? 1) * scale;
      out.horizontalScale = scale;
      if (item.dx) out.dx = item.dx * scale;
    }
    if (glyphShift !== 0) out.dx = (out.dx ?? 0) + glyphShift * item.size;
    if (tracking !== 0 && (k + 1 === items.length || items[k + 1].char !== item.char)) {
      added = tracking * item.size;
      out.width += added;
    }
    if (item.widthRange) {
      out.widthRange = { min: item.widthRange.min * scale + added, max: item.widthRange.max * scale + added };
    }
    if (shift !== 0) {
      out.dy = (item.dy ?? 0) + shift;
      out.rise = (item.rise ?? 0) + shift;
    }
    return out;
  });
}

// info with text[start, end) in capitals, in language: { info, source, at }:
// source[i] the index in info.text of the character the cased text's i
// comes from, at[k] where info.text's k is in it. Its script runs and
// levels are the characters'. Each character is cased on its own, so one
// that becomes two (ß, SS) keeps its index for both.
function casedInfo(info, start, end, language) {
  const upper = (char) => {
    try {
      return char.toLocaleUpperCase(language);
    } catch {
      return char.toUpperCase(); // not a language JavaScript knows
    }
  };
  const { text } = info;
  let cased = "";
  const source = [];
  const at = new Array(text.length + 1);
  for (let k = 0; k < text.length;) {
    const length = text.codePointAt(k) > 0xFFFF ? 2 : 1;
    const char = text.slice(k, k + length);
    const out = k >= start && k < end ? upper(char) : char;
    for (let j = 0; j < length; j++) at[k + j] = cased.length;
    for (let j = 0; j < out.length; j++) source.push(k);
    cased += out;
    k += length;
  }
  at[text.length] = cased.length;
  source.push(text.length);
  const scripts = info.scripts.map((run) => ({ ...run, start: at[run.start], end: at[run.end] }));
  const levels = info.levels ? source.slice(0, -1).map((k) => info.levels[k]) : null;
  return { info: { ...info, text: cased, scripts, levels }, source, at };
}

// A superscript or subscript segment (POSITIONS): with the font's sups or
// subs feature, if it changes every glyph but spaces, at the text's size;
// else shaped at the position's size, raised or lowered by its position, as
// InDesign sets it.
function positionedAt(segment, style, shape, withAxis) {
  const position = POSITIONS[segment.style.position];
  const plain = shapeAt(segment, style, shape, withAxis);
  if (segment.style.font.hasFeature?.(position.feature) !== false) {
    const own = shapeAt({ ...segment, features: [...segment.features, position.feature] }, style, shape, withAxis);
    const changed = own.length === plain.length && own.some((item) => !item.isSpace)
      && own.every((item, k) => item.isSpace || (item.char === plain[k].char && item.gid !== plain[k].gid));
    if (changed) return own;
  }
  const size = segment.style.fontSize;
  const rise = position.position * size;
  return shapeAt({ ...segment, style: { ...segment.style, fontSize: size * position.size } }, style, shape, withAxis)
    .map((item) => ({ ...item, dy: (item.dy ?? 0) + rise, rise }));
}

// A small capitals segment (smallCaps): with the font's smcp (and for all,
// c2sc) feature, if it has it (a font that can't say: if the feature
// changes every letter it should); else, and always for faux, those letters
// as capitals at SMALL_CAPS of the size, a stretch at a time, each item's
// char on the text as it is.
function smallCapsAt(segment, style, shape, withAxis) {
  const kind = segment.style.smallCaps;
  const all = kind === "all" || kind === "faux-all";
  const faux = kind === "faux" || kind === "faux-all";
  const upper = (char) => {
    try {
      return char.toLocaleUpperCase(segment.language);
    } catch {
      return char.toUpperCase();
    }
  };
  const shrinks = (char) => /\p{L}/u.test(char) && (all || upper(char) !== char);
  const { text } = segment;
  const plain = shapeAt(segment, style, shape, withAxis);
  const features = all ? ["smcp", "c2sc"] : ["smcp"];
  const has = features.map((tag) => segment.style.font.hasFeature?.(tag));
  if (!faux && has.every((answer) => answer === true)) {
    return shapeAt({ ...segment, features: [...segment.features, ...features] }, style, shape, withAxis);
  }
  if (!faux && has.every((answer) => answer === undefined)) {
    const own = shapeAt({ ...segment, features: [...segment.features, ...features] }, style, shape, withAxis);
    const changed = own.length === plain.length && own.some((item) => shrinks(text[item.char] ?? ""))
      && own.every((item, k) => item.char === plain[k].char && (!shrinks(text[item.char] ?? "") || item.gid !== plain[k].gid));
    if (changed) return own;
  }
  if (![...text].some(shrinks)) return plain;
  const items = [];
  const small = { ...segment.style, fontSize: segment.style.fontSize * SMALL_CAPS };
  let from = 0;
  while (from < text.length) {
    const first = String.fromCodePoint(text.codePointAt(from));
    const shrinking = shrinks(first);
    let to = from;
    while (to < text.length) {
      const char = String.fromCodePoint(text.codePointAt(to));
      if (shrinks(char) !== shrinking) break;
      to += char.length;
    }
    // The stretch's text as set, and where each of its characters comes from.
    let set = "";
    const source = [];
    for (let k = from; k < to;) {
      const char = String.fromCodePoint(text.codePointAt(k));
      const out = shrinking ? upper(char) : char;
      for (let j = 0; j < out.length; j++) source.push(k - from);
      set += out;
      k += char.length;
    }
    const piece = { ...segment, text: set, context: { text: set, start: 0 }, ...(shrinking ? { style: small } : {}) };
    for (const item of shapeAt(piece, style, shape, withAxis)) items.push({ ...item, char: from + (source[item.char] ?? 0) });
    from = to;
  }
  return items;
}

// shapeSpan without the character attributes applied after shaping.
function shapeSegments({ text, scripts, levels, direction }, start, end, runStyle, style, shape, withAxis) {
  const items = [];
  const shapeSegment = (from, to, script) => {
    // With levels, a segment's direction is its level's; without, its
    // script's, or for text in no script the paragraph's.
    const rtl = levels ? levels[from] % 2 === 1 : isRtlScript(script) || (script === "Zyyy" && direction === "rtl");
    const segment = {
      text: text.slice(from, to),
      style: runStyle,
      direction: rtl ? "rtl" : "ltr",
      script,
      language: runStyle.language ?? style.language,
      context: { text, start: from },
      // Consecutive CJK punctuation set solid as the font says (JLReq 3.1.4);
      // kanji and kana not kerned, on their em grid (Noto Serif JP kerns あ。).
      // Then the run's own (its style's, a modifier's styleRuns').
      features: [...(SOLID_SCRIPTS.has(script) ? ["chws", "-kern"] : ["chws"]), ...(runStyle.features ?? [])],
    };
    const shaped = runStyle.position ? positionedAt(segment, style, shape, withAxis)
      : runStyle.smallCaps ? smallCapsAt(segment, style, shape, withAxis)
        : shapeAt(segment, style, shape, withAxis);
    for (const item of shaped) items.push({ ...item, char: item.char + from, script });
  };
  for (const run of scripts) {
    let from = Math.max(run.start, start);
    const to = Math.min(run.end, end);
    // A segment per script run, and per level within it.
    for (let k = from + 1; levels && k < to; k++) {
      if (levels[k] === levels[k - 1]) continue;
      shapeSegment(from, k, run.script);
      from = k;
    }
    if (from < to) shapeSegment(from, to, run.script);
  }
  return items;
}

// The paragraph's items: each run shaped on its own, in its font and size,
// so nothing is kerned across a run's boundary. Items carry their run's
// leading, and char indexes the paragraph's text. An anchored object's
// character is a box item, from paragraph.objects; the text on each side of
// it is shaped on its own. given: the runs before their leading was resolved,
// for whether it's auto.
function shapeRuns(paragraph, info, runs, style, shape, given) {
  const spans = warichuSpans(runs);
  return withRuby(paragraph, info, runs, style, shape, runs.flatMap((run, r) => {
    if (run.end === run.start) return [];
    const runStyle = shapingStyleOf(paragraph.style, run);
    // A warichu run's text at its size, each item knowing its warichu's
    // text (all of it, across the runs beside it with the same settings, as
    // another modifier's restyling may have split it) and its run's size
    // (warichuItems).
    const warichu = run.warichu ? {
      ...run.warichu, ...spans[r], base: run.fontSize, ascender: run.font.ascender, descender: run.font.descender,
    } : null;
    if (warichu) runStyle.fontSize = run.fontSize * warichu.size;
    // Its brackets (WARICHU's brackets): those at its start, if it starts
    // here, and at its end, if it ends here.
    const [open, close] = warichu?.brackets ? warichuBrackets(paragraph.text, runs, r) : [run.start, run.end];
    const items = [];
    const shapeText = (start, end) => {
      if (open > start || close < end) {
        // Its brackets apart, the rest as the run.
        const [a, b] = [Math.min(Math.max(open, start), end), Math.max(Math.min(close, end), start)];
        for (const [from, to] of [[start, a], [b, end]]) items.push(...bracketItems(info, from, to, run, runStyle, warichu, style, shape));
        if (b > a) shapeText.plain(a, b);
        items.sort((x, y) => x.char - y.char);
        return;
      }
      shapeText.plain(start, end);
    };
    shapeText.plain = (start, end) => {
      for (const item of shapeSpan(info, start, end, runStyle, style, shape, run.font === style.font)) {
        const fixed = item.isSpace && FIXED_SPACE.test(paragraph.text[item.char]);
        items.push({ ...item, leading: run.leading, ...(fixed ? { fixed: true } : {}), ...(warichu ? { warichu } : {}) });
      }
    };
    let start = run.start;
    let space = null;
    for (let k = run.start; k < run.end; k++) {
      const c = paragraph.text[k];
      if (c !== OBJECT_CHARACTER && c !== TAB && c !== RIGHT_INDENT_TAB && c !== FORCED_LINE_BREAK && c !== FLUSH_SPACE && c !== INDENT_TO_HERE) continue;
      shapeText(start, k);
      if (c === OBJECT_CHARACTER) {
        items.push(objectItem(paragraph, k, run, given[r].leading === "auto"));
      } else {
        space ??= shapeSpan(textInfo(" ", "ltr", null), 0, 1, runStyle, style, shape, run.font === style.font)[0];
        items.push(c === FORCED_LINE_BREAK ? forcedBreakItem(space, k, run)
          : c === FLUSH_SPACE ? flushItem(space, k, run)
          : c === INDENT_TO_HERE ? hereItem(space, k, run)
          : tabItem(space, k, run, c === RIGHT_INDENT_TAB));
      }
      start = k + 1;
    }
    shapeText(start, run.end);
    return items;
  }));
}

// Each ruby group, { start, end, ruby, run }: runs side by side with the
// same ruby are one, run the first of them; mono ruby, a group for each of
// its base's characters (grapheme clusters, not spaces), each with its
// reading (the ruby's text parted by spaces), run the one it's in; as one
// group if they don't match in number.
function rubySpans(text, runs) {
  const spans = [];
  for (const run of runs) {
    if (!run.ruby || run.end <= run.start) continue;
    const last = spans[spans.length - 1];
    if (last && last.end === run.start && rubyKey(last.ruby) === rubyKey(run.ruby)) last.end = run.end;
    else spans.push({ start: run.start, end: run.end, ruby: run.ruby, run });
  }
  return spans.flatMap((span) => {
    if (span.ruby.kind !== "mono") return [span];
    const readings = span.ruby.text.split(/\s+/u).filter(Boolean);
    const characters = clustersOf(text, span.start, Math.min(span.end, text.length)).filter((c) => /\S/u.test(text.slice(c.start, c.end)));
    if (readings.length !== characters.length) return [span];
    return characters.map((c, k) => ({
      start: c.start, end: c.end, ruby: { ...span.ruby, text: readings[k] },
      run: runs.find((run) => run.start <= c.start && c.start < run.end) ?? span.run,
    }));
  });
}

// text's grapheme clusters from start to end, { start, end } (Intl.Segmenter's,
// else a character and the marks after it).
function clustersOf(text, start, end) {
  const part = text.slice(start, end);
  const Segmenter = globalThis.Intl?.Segmenter;
  const pieces = Segmenter
    ? [...new Segmenter(undefined, { granularity: "grapheme" }).segment(part)].map((piece) => ({ at: piece.index, text: piece.segment }))
    : [...part.matchAll(/\P{M}\p{M}*/gu)].map((match) => ({ at: match.index, text: match[0] }));
  return pieces.map((piece) => ({ start: start + piece.at, end: start + piece.at + piece.text.length }));
}

// Where room past a text's width goes, for its n characters: room before
// each and after the last, g[0..n], by how it's spread (RUBY's align and
// spread). Less than none: half of it before, half after, so the text is
// centered over what's narrower.
function rubyGaps(kind, n, extra) {
  const gaps = new Array(n + 1).fill(0);
  if (n === 0 || Math.abs(extra) < 1e-9) return gaps;
  if (extra < 0 || kind === "center" || kind === "sides" || kind === "none" || (kind === "justify" && n === 1)) {
    gaps[0] = extra / 2;
    gaps[n] = extra / 2;
  } else if (kind === "start") gaps[n] = extra;
  else if (kind === "end") gaps[0] = extra;
  else if (kind === "1-1-1") gaps.fill(extra / (n + 1));
  else if (kind === "justify") for (let k = 1; k < n; k++) gaps[k] = extra / (n - 1);
  else for (let k = 0; k <= n; k++) gaps[k] = k === 0 || k === n ? extra / n / 2 : extra / n; // 1-2-1
  return gaps;
}

// Kana a ruby may reach over (JLReq 3.3): hiragana, katakana and the long
// vowel mark.
const KANA = /[\p{Script=Hiragana}\p{Script=Katakana}ーｰ]/u;

// The paragraph's items with each ruby group's (rubyOf) ruby: its text
// shaped at its size, in its base's font, in its first letter's direction
// (else its base's); a base narrower than it spaced to its width by its
// spread, less what it may reach over kana beside it (its overhang); the
// base's items taller (or deeper, under) by the ruby and its gap, so the
// line makes room for it. Each base item has rubyGroup, its group's start;
// the first has rubyText, the ruby's items and how to set them, which
// expandRuby sets on the line.
const RTL_LETTER = /[\p{Script=Arabic}\p{Script=Hebrew}\p{Script=Syriac}\p{Script=Thaana}\p{Script=Nko}\p{Script=Samaritan}\p{Script=Mandaic}\p{Script=Adlam}\p{Script=Hanifi_Rohingya}\p{Script=Yezidi}]/u;

function withRuby(paragraph, info, runs, style, shape, items) {
  const spans = rubySpans(info.text, runs);
  if (spans.length === 0) return items;
  const out = items.slice();
  const inRuby = new Uint8Array(info.text.length);
  for (const span of spans) inRuby.fill(1, span.start, Math.min(span.end, info.text.length));
  const levelAt = (k) => (info.levels ? info.levels[k] : info.direction === "rtl" ? 1 : 0);
  for (const { start, end, ruby, run } of spans) {
    const at = [];
    out.forEach((item, k) => {
      if (item.char >= start && item.char < end && (item.kind ?? "glyph") === "glyph") at.push(k);
    });
    if (at.length === 0) continue;
    // Its font: its own, or its base's; else one that has its characters.
    const own = fontNamed(ruby.font, paragraph.style);
    const has = (font) => font && (!font.covers || font.covers(ruby.text));
    const rubyFont = [own ?? run.font, run.font, ...(paragraph.style.fallbackFonts ?? [])].find(has) ?? own ?? run.font;
    const rubyStyle = shapingStyleOf(paragraph.style, {
      ...run, font: rubyFont, fontSize: run.fontSize * ruby.size, tracking: ruby.tracking, horizontalScale: ruby.horizontalScale,
      baselineShift: 0, glyphShift: 0, position: null, smallCaps: ruby.smallCaps, allCaps: ruby.allCaps, language: ruby.language ?? run.language,
      features: ruby.features.length > 0 ? featureList([...run.features, ...ruby.features]) : run.features,
      variations: ruby.variations ?? (rubyFont === run.font ? run.variations : null),
    });
    // Its direction: its first letter's, else its base's.
    const letter = /\p{L}/u.exec(ruby.text)?.[0];
    const baseRtl = levelAt(start) % 2 === 1;
    const rtl = letter ? RTL_LETTER.test(letter) : baseRtl;
    const glyphs = shapeSpan(textInfo(ruby.text, rtl ? "rtl" : "ltr", null), 0, ruby.text.length, rubyStyle, style, shape, rubyFont === style.font);
    if (glyphs.length === 0) continue;
    // Its width, without the tracking after its last letter.
    const width = glyphs.reduce((sum, glyph) => sum + glyph.width, 0) - (ruby.tracking / 1000) * rubyStyle.fontSize;
    const baseWidth = at.reduce((sum, k) => sum + out[k].width, 0);
    const extra = width - baseWidth;
    // How far it reaches over kana before and after its base, at most its
    // overhang, and the kana's width.
    const hang = { before: 0, after: 0 };
    if (extra > 0) {
      const limit = { none: 0, ruby: rubyStyle.fontSize, "ruby-half": rubyStyle.fontSize / 2, base: run.fontSize, "base-half": run.fontSize / 2, any: Infinity }[ruby.overhang];
      // Half of that, if another ruby's base is on its far side.
      const room = (char, far) => {
        if (char < 0 || char >= info.text.length || inRuby[char] || !KANA.test(info.text[char])) return 0;
        const kana = out.filter((item) => item.char === char).reduce((sum, item) => sum + item.width, 0);
        return Math.min(limit, kana) / (far >= 0 && far < info.text.length && inRuby[far] ? 2 : 1);
      };
      const can = { before: room(start - 1, start - 2), after: room(end, end + 1) };
      hang.before = Math.min(can.before, extra / 2);
      hang.after = Math.min(can.after, extra / 2);
      // A side that may reach further takes what the other can't.
      const more = Math.min(can.before - hang.before, extra - hang.before - hang.after);
      hang.before += more;
      hang.after += Math.min(can.after - hang.after, extra - hang.before - hang.after);
      if (ruby.spread === "none") {
        const rest = extra - hang.before - hang.after;
        hang.before += rest / 2;
        hang.after += rest / 2;
      }
    }
    // A narrower base spaced to the rest: each character's glyphs moved by
    // the room on its left, and one of them wider by the room on both
    // sides: its last, or right to left (its cell drawn mirrored), its
    // first, so a mark stays on its letter.
    const spread = extra - hang.before - hang.after;
    if (spread > 1e-9) {
      const chars = [...new Set(at.map((k) => out[k].char))];
      const gaps = rubyGaps(ruby.spread, chars.length, spread);
      chars.forEach((char, n) => {
        const lead = n === 0 ? gaps[0] : gaps[n] / 2;
        const trail = n === chars.length - 1 ? gaps[n + 1] : gaps[n + 1] / 2;
        const own = at.filter((k) => out[k].char === char);
        const rtlChar = levelAt(char) % 2 === 1;
        for (const k of own) out[k] = { ...out[k], dx: (out[k].dx ?? 0) + (rtlChar ? trail : lead) };
        const wide = rtlChar ? own[0] : own[own.length - 1];
        out[wide] = { ...out[wide], width: out[wide].width + lead + trail };
      });
    }
    // Where it sits: over the base's ascent, or under its descent.
    const ascent = Math.max(...glyphs.map((glyph) => glyph.ascent ?? 0));
    const descent = Math.max(...glyphs.map((glyph) => glyph.descent ?? 0));
    const over = ruby.position === "over";
    const baseAscent = Math.max(...at.map((k) => out[k].ascent ?? 0));
    const baseDescent = Math.max(...at.map((k) => out[k].descent ?? 0));
    const dy = over ? baseAscent + ruby.gap + descent : -(baseDescent + ruby.gap + ascent);
    for (const k of at) {
      out[k] = over
        ? { ...out[k], rubyGroup: start, ascent: Math.max(out[k].ascent ?? 0, dy + ascent) }
        : { ...out[k], rubyGroup: start, descent: Math.max(out[k].descent ?? 0, -dy + descent) };
    }
    out[at[0]] = {
      ...out[at[0]],
      rubyText: { group: start, items: glyphs, width, rtl, baseRtl, hang, align: ruby.align, dy, paint: ruby.paint },
    };
  }
  return out;
}

// A line's ruby (withRuby) as items of their own, after its base's last
// item, over its base where the base is drawn and the kana it reaches over
// (but not past the line's ends: moved in, at its start or end), set by
// its align when the base is wider, right to left for a ruby set so,
// raised (or lowered) by its dy. Not the text's (char -1), so the caret
// and selection pass them by; drawn in the ruby's paint, else its base's.
function expandRuby(line) {
  if (!line.items.some((item) => item.rubyText)) return;
  const items = line.items.slice();
  const text = items.filter((item) => item.char >= 0);
  const lineLeft = Math.min(...text.map((item) => item.x));
  const lineRight = Math.max(...text.map((item) => item.x + (item.drawnWidth ?? item.width)));
  for (const head of line.items.filter((item) => item.rubyText)) {
    const { group, items: glyphs, width, rtl, baseRtl, hang, align, dy, paint } = head.rubyText;
    const base = items.filter((item) => item.rubyGroup === group);
    let left = Math.min(...base.map((item) => item.x)) - (baseRtl ? hang.after : hang.before);
    let right = Math.max(...base.map((item) => item.x + (item.drawnWidth ?? item.width))) + (baseRtl ? hang.before : hang.after);
    const shift = left < lineLeft ? lineLeft - left : right > lineRight ? lineRight - right : 0;
    left += shift;
    right += shift;
    // Its characters, and the room past its width before each.
    const chars = [...new Set(glyphs.map((glyph) => glyph.char))];
    const gaps = rubyGaps(align, chars.length, right - left - width);
    let n = -1;
    let pen = 0;
    const placed = glyphs.map((glyph, k) => {
      if (k === 0 || glyphs[k - 1].char !== glyph.char) pen += gaps[++n];
      const at = pen;
      pen += glyph.width;
      return {
        ...glyph, char: -1, ruby: true, x: rtl ? right - at - glyph.width : left + at,
        dy: (glyph.dy ?? 0) + dy, rise: (glyph.rise ?? 0) + dy, ...(paint ? { paint } : {}),
      };
    });
    const last = items.reduce((found, item, k) => (item.rubyGroup === group ? k : found), -1);
    items.splice(last + 1, 0, ...placed);
  }
  line.items = items;
}

// Each warichu run's warichu, { start, end }: its text and that of the
// runs beside it with the same settings, one warichu.
function warichuSpans(runs) {
  const spans = [];
  for (let r = 0; r < runs.length; r++) {
    if (!runs[r].warichu) continue;
    const previous = spans[r - 1];
    const same = previous && runs[r - 1].end === runs[r].start
      && JSON.stringify(runs[r - 1].warichu) === JSON.stringify(runs[r].warichu);
    spans[r] = same ? previous : { start: runs[r].start, end: runs[r].end };
    spans[r].end = runs[r].end;
  }
  return spans;
}

// A warichu run's text but its brackets, [from, to): past those its warichu
// (runs[r]'s, and the runs' beside it with the same) starts and ends with,
// if it starts or ends in this run.
function warichuBrackets(text, runs, r) {
  const run = runs[r];
  const same = (other) => other && JSON.stringify(other.warichu ?? null) === JSON.stringify(run.warichu);
  let from = run.start;
  if (!(r > 0 && same(runs[r - 1]) && runs[r - 1].end === run.start)) {
    while (from < run.end && /[\p{Ps}\p{Pi}]/u.test(text[from])) from++;
  }
  let to = run.end;
  if (!(same(runs[r + 1]) && runs[r + 1].start === run.end)) {
    while (to > from && /[\p{Pe}\p{Pf}]/u.test(text[to - 1])) to--;
  }
  return [from, to];
}

// A warichu's brackets [from, to) as tall as its lines together: at the
// size whose em is that, in the middle of the text's em, so as high and
// deep as its warichu item (warichuItem). Not its items: the line sets
// them as any other.
function bracketItems(info, from, to, run, runStyle, warichu, style, shape) {
  if (to <= from) return [];
  const { lines, gap, base, ascender, descender } = warichu;
  const height = lines * base * warichu.size * (ascender - descender) + (lines - 1) * gap;
  const size = height / (ascender - descender);
  const shift = ((base - size) * (ascender + descender)) / 2;
  const top = (base * (ascender + descender)) / 2 + height / 2;
  return shapeSpan(info, from, to, { ...runStyle, fontSize: size }, style, shape, run.font === style.font).map((item) => ({
    ...item, leading: run.leading, ascent: top, descent: height - top,
    dy: (item.dy ?? 0) + shift, rise: (item.rise ?? 0) + shift,
  }));
}

// A conjunct as one cluster: each item of a letter a virama joins to the
// syllable before it (continuesSyllable) takes that syllable's char, as
// HarfBuzz merges clusters, so nothing that goes between clusters (letter
// spacing, breaks, gaps) splits it: स्व is one, not स् and व. The items, changed.
function joinSyllables(items, text) {
  for (let j = 1; j < items.length; j++) {
    const [a, b] = [items[j - 1], items[j]];
    if (a.kind === "glyph" && b.kind === "glyph" && b.char > a.char && continuesSyllable(text, b.char)) {
      const own = b.char;
      for (let k = j; k < items.length && items[k].char === own; k++) items[k].char = a.char;
    }
  }
  return items;
}

export const TAB = "\t";
// A forced line break (InDesign's Shift-Return): the line ends there, and the
// paragraph goes on on the next.
export const FORCED_LINE_BREAK = "\u2028";
// InDesign's right indent tab (Shift-Tab there): its text ends at the line's end.
export const RIGHT_INDENT_TAB = "\u0008";
// InDesign's flush space: as wide as a word space, it takes all the stretch
// of a justified line it's on, before anything else (an expansion of kind
// "flush"), and the justifying modifiers justify a last line with one.
export const FLUSH_SPACE = "\u2001";
// InDesign's Indent to Here (Cmd-\ there): it takes no room, and the
// paragraph's lines after the one it's on start where it is set, to the
// paragraph's end, or the next one's.
export const INDENT_TO_HERE = "\u0007";
// Spaces of their own width, as InDesign's en, em, thin, hair and others:
// they break and trail a line as word spaces do, but don't change with the
// word spacing or justification.
const FIXED_SPACE = /[\u2000\u2002-\u2006\u2008-\u200A\u205F\u3000]/;

// A flush space's item: a word space's glyph and width.
function flushItem(space, char, run) {
  const width = space?.width ?? run.fontSize / 4;
  return {
    ...(space ?? { font: run.font, size: run.fontSize, ascent: run.font.ascender * run.fontSize, descent: -run.font.descender * run.fontSize }),
    kind: "glyph", char, width, isSpace: true, flush: true, leading: run.leading, x: 0, script: "Zyyy",
  };
}

// A tab's item: a space's glyph, so nothing is drawn, as wide as a space
// (its unit) until its line sets it (setTabs). Like a box, no letter
// spacing beside it and no glyph scaling.
function tabItem(space, char, run, toEnd) {
  const width = space?.width ?? run.fontSize / 4;
  return {
    ...(space ?? { font: run.font, size: run.fontSize, ascent: run.font.ascender * run.fontSize, descent: -run.font.descender * run.fontSize }),
    kind: "tab", char, width, unit: width, isSpace: false, leading: run.leading, x: 0, script: "Zyyy",
    ...(toEnd ? { toEnd: true } : {}),
  };
}

// An Indent to Here's item: a space's glyph, so nothing is drawn, 0 wide.
// Not a space: it doesn't trail its line, and a word goes on past it.
function hereItem(space, char, run) {
  return {
    ...(space ?? { font: run.font, size: run.fontSize, ascent: run.font.ascender * run.fontSize, descent: -run.font.descender * run.fontSize }),
    kind: "glyph", char, width: 0, isSpace: false, here: true, leading: run.leading, x: 0, script: "Zyyy",
  };
}

// A forced line break's item: a space's glyph, so nothing is drawn, 0 wide.
// A space, so it trails its line: never spaced, scaled or measured.
function forcedBreakItem(space, char, run) {
  return {
    ...(space ?? { font: run.font, size: run.fontSize, ascent: run.font.ascender * run.fontSize, descent: -run.font.descender * run.fontSize }),
    kind: "line-end", char, width: 0, isSpace: true, leading: run.leading, x: 0, script: "Zyyy",
  };
}

// An anchored object's box item: as wide as the object, its height above the
// baseline, as an inline object is set in InDesign. With auto leading its
// leading is its height, if that's more than the run's, so it starts at the
// line above's baseline with no space above it; with a fixed leading the
// run's, so a tall object reaches into the line above. paragraph.objects: [{ char, width, height }], char the index of
// its character; one not listed has no size.
function objectItem(paragraph, char, run, autoLeading) {
  const object = (paragraph.objects ?? []).find((o) => o.char === char) ?? { width: 0, height: 0 };
  const width = Math.max(object.width ?? 0, 0);
  const height = Math.max(object.height ?? 0, 0);
  return {
    kind: "box", char, font: run.font, size: run.fontSize, width, ascent: height, descent: 0, isSpace: false,
    leading: autoLeading ? Math.max(run.leading, height) : run.leading, x: 0,
  };
}

// spaceWidth(item): the width of a space in the item's font and size, the
// unit of letter spacing; 0 when the paragraph has no letter spacing, unless
// always (a "gap"'s unit).
function spaceWidthsOf(used, runs, shapeText) {
  const widths = new Map();
  return (item, always = false) => {
    if (!used && !always) return 0;
    const key = `${runs.findIndex((run) => run.font === item.font)}|${item.size}`;
    if (!widths.has(key)) {
      // A plain space: the unit isn't tracked, scaled or raised.
      const run = { ...runs[0], font: item.font, fontSize: item.size, tracking: 0, horizontalScale: 1, position: null, allCaps: false };
      widths.set(key, shapeText(" ", run)[0]?.width ?? 0);
    }
    return widths.get(key);
  };
}

// Letter spacing is there if the settings vary it, or a line of one word may
// need it (Single Word Justification's Full Justify).
function usesLetterSpacing({ letterSpacing: { min, desired, max }, singleWord }) {
  return min !== 0 || desired !== 0 || max !== 0 || singleWord === "full";
}

function usesGlyphExpansions({ glyphScaling: { min, desired, max }, widthAxis }) {
  return min !== 1 || desired !== 1 || max !== 1 || widthAxis !== null;
}

// Where lines may end, in order. Each candidate is { end, kind, char,
// penalty, pre }: the line takes the items before end, then pre (the
// hyphen); char is where the next line starts in the text. Returns them and
// the breaks inside words (kind "inside"), which a line takes only when it
// must (breaksInsideWords).
//
// Without lineBreaks: after each space, after a forced line break, after a
// tab, after a dash between two words ("precisely—having", "well-known"),
// after a soft hyphen, whatever the hyphenation settings, with a hyphen, at
// each hyphenation point the paragraph's settings allow, in words without
// one, and at the paragraph end. With it (UAX #14, linebreak.js): where it says, after a
// forced line break, at hyphenation points it doesn't already break at, and
// at the end; kinds by what's before the break: "space", "tab", "hyphen"
// (a soft hyphen, which gets a hyphen as a hyphenation point does), "dash",
// else "char" (between ideographs, after a slash, between Thai words).
function breakCandidates(paragraph, items, runs, scripts, style, shapeText, hyphenate, lineBreaks) {
  const { text } = paragraph;
  const charAt = (end) => (end < items.length ? items[end].char : text.length);
  const candidates = [];
  // After a forced line break, a break every line before it must take
  // (lineFrom); none just before it, which would leave it to start the next
  // line.
  items.forEach((item, index) => {
    if (index + 1 >= items.length) return;
    if (item.kind === "line-end") {
      candidates.push({ end: index + 1, kind: "line-end", char: charAt(index + 1), penalty: 0, pre: [] });
    } else if (!lineBreaks && item.isSpace && !items[index + 1].isSpace && items[index + 1].kind !== "line-end") {
      // After a run of spaces, not inside it, as UAX #14 and the plug-in break.
      candidates.push({ end: index + 1, kind: "space", char: charAt(index + 1), penalty: 0, pre: [] });
    }
  });

  // A break inside a word needs an item to start exactly there; a point
  // inside a ligature isn't one.
  const itemAt = new Map();
  items.forEach((item, j) => {
    if (j > 0 && item.char !== items[j - 1].char && !items[j - 1].isSpace) itemAt.set(item.char, j);
  });

  const settings = style.hyphenation;
  // The hyphen is shaped on its own, in the run of the letter before it, so
  // it isn't kerned to that letter.
  const hyphens = new Map();
  const hyphenIn = (run) => {
    if (!hyphens.has(run)) hyphens.set(run, { ...shapeText("-", run)[0], char: -1 });
    return hyphens.get(run);
  };
  const runAt = (k) => runs.find((r) => r.start < k && k <= r.end);
  // The hyphen at a hyphenation point k, item j starting the next line. The
  // last cluster before it was kerned against the letter after it; shaped
  // with the hyphen instead, it may be narrower or wider (EB Garamond kerns
  // "r" before "a"). The difference goes to the hyphen: moved by it (dx) and
  // its width changed by it, so the line is as wide as the text shaped to the
  // hyphen, and the cluster is drawn as it is. Only when the cluster shapes
  // to the same glyphs on its own, left to right.
  const tails = new Map();
  const hyphenAfter = (j, k) => {
    const run = runAt(k);
    const hyphen = hyphenIn(run);
    const from = items[j - 1].char;
    let first = j - 1;
    while (first > 0 && items[first - 1].char === from) first--;
    const script = scripts.find((r) => r.start <= from && from < r.end)?.script;
    if (style.direction !== "ltr" || isRtlScript(script) || from < 0 || hyphen.dx || hyphen.dy) return hyphen;
    const key = `${runs.indexOf(run)}|${text.slice(from, k)}`;
    if (!tails.has(key)) tails.set(key, shapeText(text.slice(from, k) + "-", run));
    const shaped = tails.get(key);
    const letters = shaped.slice(0, -1);
    const cluster = items.slice(first, j);
    if (shaped.at(-1).char !== k - from || letters.length !== cluster.length || letters.some((item, n) => item.gid !== cluster[n].gid)) return hyphen;
    const sum = (list) => list.reduce((total, item) => total + item.width, 0);
    const kern = sum(letters) - sum(cluster);
    const shift = kern + shaped.at(-1).width - hyphen.width;
    if (Math.abs(shift) < 1e-9) return hyphen;
    const range = hyphen.widthRange;
    return { ...hyphen, width: hyphen.width + shift, dx: kern, ...(range ? { widthRange: { min: range.min + shift, max: range.max + shift } } : {}) };
  };
  // A hyphenation point k inside a ligature (o|ffi|ce at of-fice): its line
  // ends before the ligature, then the ligature's text before k shaped with
  // a hyphen (pre: "f-"); the next line starts with the rest shaped on its
  // own (post: "fi"), then the items after the ligature (from resume). Each
  // piece in the ligature's run and the paragraph's features, its chars the
  // paragraph's. Null where the cluster isn't a ligature of glyphs, in a
  // left to right run, or a piece shapes with the hyphen in a ligature.
  const splitLigature = (k) => {
    let first = -1;
    for (let j = 0; j < items.length && items[j].char < k; j++) {
      if (items[j].char >= 0 && (first < 0 || items[j].char !== items[first].char)) first = j;
    }
    if (first < 0) return null;
    const from = items[first].char;
    let resume = first;
    while (resume < items.length && items[resume].char === from) resume++;
    const to = resume < items.length ? items[resume].char : text.length;
    const cluster = items.slice(first, resume);
    const script = scripts.find((r) => r.start <= from && from < r.end)?.script;
    if (!(from < k && k < to) || resume >= items.length || style.direction !== "ltr" || isRtlScript(script)
      || cluster.some((item) => item.kind !== "glyph" || item.isSpace)) return null;
    const run = runAt(k);
    const pre = shapeText(text.slice(from, k) + "-", run);
    if (pre.at(-1).char !== k - from || pre.slice(0, -1).some((item) => item.char >= k - from)) return null;
    const post = shapeText(text.slice(k, to), run);
    return {
      end: first, resume,
      pre: pre.map((item, n) => ({ ...item, char: n === pre.length - 1 ? -1 : from + item.char })),
      post: post.map((item) => ({ ...item, char: k + item.char })),
    };
  };
  // The slider doesn't forbid a hyphen, nor allow a forbidden one.
  const hyphenPenalty = settings.penalty >= FORBIDDEN ? settings.penalty
    : Math.min(settings.penalty * hyphenFactor(settings.weight), FORBIDDEN - 1);
  // A break after a hyphen typed in the text costs as one the hyphenator
  // gives (TeX's \exhyphenpenalty, Adobe's Paragraph Composer's too:
  // tests/break-probe.mjs), but is never forbidden; after a dash, nothing.
  const dashPenalty = (dash) => (dash === "-" || dash === "\u2010" ? Math.min(hyphenPenalty, FORBIDDEN - 1) : 0);

  let inside;
  if (lineBreaks) {
    inside = [];
    // Where each item starts, after a space too.
    const startAt = new Map();
    items.forEach((item, j) => {
      if (j > 0 && item.char !== items[j - 1].char && !startAt.has(item.char)) startAt.set(item.char, j);
    });
    for (const { at, inside: fallback } of lineBreaks.breaks(text, { strictness: style.lineBreak, language: style.language })) {
      const j = startAt.get(at);
      if (j === undefined) continue;
      const before = items[j - 1];
      if (before.kind === "line-end" || items[j].kind === "line-end") continue;
      if (fallback) {
        if (before.kind === "glyph" && items[j].kind === "glyph") inside.push({ end: j, kind: "inside", char: at, penalty: 0, pre: [] });
        continue;
      }
      const kind = before.isSpace ? "space" : before.kind === "tab" ? "tab"
        : text[at - 1] === SOFT_HYPHEN ? "hyphen" : /\p{Pd}/u.test(text[at - 1]) ? "dash" : "char";
      // A soft hyphen starting a word keeps the word whole: no break after it.
      if (kind === "hyphen" && !/\S/u.test(text[at - 2] ?? "")) continue;
      candidates.push(kind === "hyphen"
        ? { end: j, kind, char: at, penalty: hyphenPenalty, pre: [hyphenIn(runAt(at))] }
        : { end: j, kind, char: at, penalty: kind === "dash" ? dashPenalty(text[at - 1]) : 0, pre: [] });
    }
  } else {
    inside = breaksInsideWords(text, items);
    // After a tab (UAX #14's class BA), unless a space or another tab
    // follows, which the line takes too.
    items.forEach((item, j) => {
      if (j > 0 && items[j - 1].kind === "tab" && !item.isSpace && item.kind !== "tab") {
        candidates.push({ end: j, kind: "tab", char: item.char, penalty: 0, pre: [] });
      }
    });

    for (const match of text.matchAll(/(?<=[\p{L}\p{N}])[-‐–—](?=[\p{L}\p{N}])/gu)) {
      const k = match.index + 1;
      const j = itemAt.get(k);
      if (j !== undefined) candidates.push({ end: j, kind: "dash", char: k, penalty: dashPenalty(match[0]), pre: [] });
    }
    // After a soft hyphen inside a word, as UAX #14 breaks, with a hyphen.
    for (const match of text.matchAll(/(?<=\S)\u00AD(?=\S)/gu)) {
      const k = match.index + 1;
      const j = itemAt.get(k);
      if (j !== undefined) candidates.push({ end: j, kind: "hyphen", char: k, penalty: hyphenPenalty, pre: [hyphenIn(runAt(k))] });
    }
  }

  if (settings.enabled && hyphenate) {
    const penalty = hyphenPenalty;
    // Where UAX #14 already breaks, a hyphenation point adds nothing.
    const taken = new Set(lineBreaks ? candidates.map((c) => c.end) : []);
    // Where the last word starts, if it may not hyphenate.
    let lastWord = text.length;
    if (!settings.lastWord) {
      const letter = /\p{L}/u;
      while (lastWord > 0 && !letter.test(text[lastWord - 1])) lastWord--;
      while (lastWord > 0 && letter.test(text[lastWord - 1])) lastWord--;
    }
    // No hyphen between letters that join.
    const joined = (k) => isJoiningScript(scripts.find((r) => r.start < k && k <= r.end)?.script);
    // A word with a soft hyphen breaks only there, as in TeX and InDesign;
    // one at its start keeps it whole.
    const soft = new Set();
    if (text.includes(SOFT_HYPHEN)) {
      for (const word of text.matchAll(/\S+/gu)) {
        if (word[0].includes(SOFT_HYPHEN)) for (let k = word.index + 1; k < word.index + word[0].length; k++) soft.add(k);
      }
    }
    for (const k of hyphenationPointsOf(text, runs, hyphenate, style)) {
      const j = itemAt.get(k);
      if (taken.has(j) || k > lastWord || joined(k) || soft.has(k) || !hyphenAllowed(text, k, settings)) continue;
      if (j !== undefined) {
        candidates.push({ end: j, kind: "hyphen", char: k, penalty, pre: [hyphenAfter(j, k)] });
        continue;
      }
      const split = splitLigature(k);
      if (split) candidates.push({ ...split, kind: "hyphen", char: k, penalty });
    }
  }

  // No break between two characters of No Break text (InDesign's), but at
  // a forced line break.
  const bound = noBreakBetween(text, runs);
  const allowed = (c) => !bound || c.kind === "line-end" || !bound(c.char);
  candidates.push({ end: items.length, kind: "end", char: text.length, penalty: 0, pre: [] });
  return { candidates: candidates.filter(allowed).sort((a, b) => a.end - b.end), inside: inside.filter(allowed) };
}

// Where text may hyphenate, in order: hyphenate(text, language) for each
// language its runs are hyphenated in, each keeping its points where the
// letter before is in a run hyphenated in that language. One call if
// they're all in one. A run in the paragraph's language is hyphenated in
// style.hyphenation.language, if there is one.
function hyphenationPointsOf(text, runs, hyphenate, style) {
  const override = style.hyphenation.language;
  const hyphenatedIn = (run) => (override && run.language === style.language ? override : run.language);
  const languages = [...new Set(runs.map(hyphenatedIn))];
  if (languages.length === 1) return hyphenate(text, languages[0]);
  const languageAt = (k) => {
    const run = runs.find((each) => each.start < k && k <= each.end);
    return run ? hyphenatedIn(run) : undefined;
  };
  return languages.flatMap((language) => hyphenate(text, language).filter((k) => languageAt(k) === language)).sort((a, b) => a - b);
}

// For text with No Break runs or ruby: whether a break at k, between
// text[k - 1] and text[k], has No Break text on both sides, or one ruby
// group's base (rubySpans), so may not be taken. Null without either.
function noBreakBetween(text, runs) {
  const spans = rubySpans(text, runs);
  if (!runs.some((run) => run.noBreak) && spans.length === 0) return null;
  const held = new Uint8Array(text.length);
  for (const run of runs) if (run.noBreak) held.fill(1, run.start, run.end);
  const group = new Int32Array(text.length);
  spans.forEach((span, n) => group.fill(n + 1, span.start, Math.min(span.end, text.length)));
  return (k) => k > 0 && k < text.length && ((held[k - 1] === 1 && held[k] === 1) || (group[k] > 0 && group[k - 1] === group[k]));
}

const SOFT_HYPHEN = "\u00AD";

const HANGUL = /\p{Script=Hangul}/u;

// Where a line may end inside a word, only when the word doesn't fit on a
// line of its own or every line without it stretches past the tolerance, in
// order: between two Hangul syllables, which Korean allows. A syllable of separate jamo is one item, or
// several with the same char, so it isn't split.
function breaksInsideWords(text, items) {
  if (!HANGUL.test(text)) return [];
  const breaks = [];
  items.forEach((item, j) => {
    const before = items[j - 1];
    if (!before || item.kind !== "glyph" || before.kind !== "glyph" || item.char === before.char) return;
    if (HANGUL.test(text[before.char]) && HANGUL.test(text[item.char])) {
      breaks.push({ end: j, kind: "inside", char: item.char, penalty: 0, pre: [] });
    }
  });
  return breaks;
}

// Where a word may break as a last resort, when not even part of it fits on
// a line otherwise (lineWithNoEndFitting), in order: between any two
// clusters of visible glyphs, kind "inside", as InDesign's breaks inside a
// word are: not before a mark, a joiner or a variation selector, nor after
// a joiner, nor between letters that join (Arabic), and not where there's a
// break already; nor before closing punctuation (a full stop, a closing
// bracket or quote), nor after an opening bracket or quote, so none is left
// on its own.
function lastResortBreaks(text, items, candidates, inside) {
  // A break inside a ligature ends its line at the ligature, but isn't a
  // break there.
  const taken = new Set([...candidates.filter((c) => !c.post), ...inside].map((c) => c.end));
  const breaks = [];
  for (let j = 1; j < items.length; j++) {
    const [a, b] = [items[j - 1], items[j]];
    if (a.kind !== "glyph" || b.kind !== "glyph" || a.isSpace || b.isSpace || !(b.char > a.char) || taken.has(j)) continue;
    if (/[\p{M}\p{Pe}\p{Pf}\p{Po}\u200C\u200D\uFE00-\uFE0F\uDC00-\uDFFF]/u.test(text[b.char]) || /[\p{Ps}\p{Pi}\u200C\u200D]/u.test(text[b.char - 1])) continue;
    if (isJoiningScript(a.script) && isJoiningScript(b.script)) continue;
    breaks.push({ end: j, kind: "inside", char: b.char, penalty: 0, pre: [] });
  }
  return breaks;
}

function hyphenAllowed(text, k, { minWord, minBefore, minAfter, capitalized }) {
  const letter = /\p{L}/u;
  let start = k;
  while (start > 0 && letter.test(text[start - 1])) start--;
  let end = k;
  while (end < text.length && letter.test(text[end])) end++;
  if (end - start < minWord || k - start < minBefore || end - k < minAfter) return false;
  return capitalized || text[start] === text[start].toLowerCase();
}

// lead: items a lineStart hook set at the start of the line, and the fixed
// space after them, an expansion of kind "indent"; or, atEnd, the space and
// then the items, after the line's last visible item, before any spaces
// ending it (line.tail of them).
// The line's height is its items' (an empty line takes endHeight, the
// paragraph end's): their greatest ascent, descent and leading.
// The items with warichu (shapeRuns) as the line breaker sees them: each
// as wide as its share of its lines, its own width kept (fullWidth), its
// spaces fixed, so nothing in it stretches; its first character's and its
// last's with its padding there (warichuStart, warichuEnd).
function warichuItems(items) {
  if (!items.some((item) => item.warichu)) return items;
  const ends = new Map(); // a warichu's start → its first and last characters
  for (const item of items) {
    if (!item.warichu) continue;
    const known = ends.get(item.warichu.start);
    if (!known) ends.set(item.warichu.start, { first: item.char, last: item.char });
    else Object.assign(known, { first: Math.min(known.first, item.char), last: Math.max(known.last, item.char) });
  }
  const seen = new Set();
  return items.map((item) => {
    if (!item.warichu) return item;
    const { widthRange, ...rest } = item;
    const { first, last } = ends.get(item.warichu.start);
    // A character's first item holds its padding.
    const once = !seen.has(item.char);
    seen.add(item.char);
    const start = once && item.char === first && item.warichu.paddingStart > 0;
    const end = once && item.char === last && item.warichu.paddingEnd > 0;
    const padding = (start ? item.warichu.paddingStart : 0) + (end ? item.warichu.paddingEnd : 0);
    return {
      ...rest, fullWidth: item.width, width: item.width / item.warichu.lines + padding,
      ...(item.isSpace ? { fixed: true } : {}), ...(start ? { warichuStart: true } : {}), ...(end ? { warichuEnd: true } : {}),
    };
  });
}

// For a run's text, whether a break isn't allowed: at a hyphenation point
// in text with noHyphenation; inside a warichu, at a hyphenation point, or
// with fewer than its minBefore characters of it before or minAfter after.
// Null if nothing holds a break.
function heldBreaks(text, runs) {
  const plain = runs.filter((run) => run.noHyphenation);
  const warichus = [];
  for (const run of runs) {
    if (!run.warichu) continue;
    const last = warichus[warichus.length - 1];
    if (last && last.end === run.start && JSON.stringify(last.warichu) === JSON.stringify(run.warichu)) last.end = run.end;
    else warichus.push({ start: run.start, end: run.end, warichu: run.warichu });
  }
  if (plain.length === 0 && warichus.length === 0) return null;
  const count = (from, to) => [...text.slice(from, to).trim()].length;
  return (candidate) => {
    const at = candidate.char;
    if (candidate.kind === "end" || candidate.kind === "line-end") return false;
    if (candidate.kind === "hyphen" && plain.some((run) => (run.start <= at - 1 && at - 1 < run.end) || (run.start <= at && at < run.end))) return true;
    const w = warichus.find((each) => each.start < at && at < each.end);
    if (!w) return false;
    if (candidate.kind === "hyphen" || candidate.kind === "inside") return true;
    return count(w.start, at) < w.warichu.minBefore || count(at, w.end) < w.warichu.minAfter;
  };
}

// A line's items with each warichu's part on it (its items before the
// line's trailing spaces) one item, warichuItem's; its expansions without
// those inside a part, on the items as they're then.
function collapseWarichu(items, expansions, tailAt, warichu) {
  const out = [];
  const at = []; // each item's index among out
  const parts = [];
  for (let k = 0; k < items.length;) {
    const w = items[k].warichu;
    if (!w || k >= tailAt) {
      at[k] = out.length;
      out.push(items[k]);
      k++;
      continue;
    }
    let end = k + 1;
    while (end < tailAt && items[end].warichu?.start === w.start) end++;
    for (let j = k; j < end; j++) at[j] = out.length;
    out.push(warichuItem(items.slice(k, end), warichu));
    parts.push([k, end]);
    k = end;
  }
  const inside = (e) => parts.some(([a, b]) => (e.count > 0
    ? e.after + 1 <= b - 1 && e.after + e.count >= a
    : e.after >= a && e.after <= b - 2));
  return {
    items: out,
    expansions: expansions.filter((e) => !inside(e)).map((e) => (e.after >= 0 ? { ...e, after: at[e.after] } : e)),
  };
}

// A warichu's part on a line as one item ({ kind: "warichu" }): its text
// in up to its lines, balanced, each as short as can be with the longest as
// short as it can be, breaking where the text may (breaks: the items a
// break may come before; between any two clusters if those are too few),
// a line's trailing spaces left out. As wide as its longest line, its lines
// aligned in that (align), stacked in the middle of its text's em: parts,
// each { item, rx, width, dy }, rx from its start as it reads, dy up from
// the baseline (expandWarichu).
function warichuItem(fragment, { breaks, glue }) {
  const w = fragment[0].warichu;
  // Each run of word spaces as wide as the line's glue makes it, in its
  // first space; and whether it may stretch where a line is spread, it and
  // the gaps beside it (held: the items a gap before which may not).
  const glued = new Map();
  const held = new Set();
  for (let j = 0; j < fragment.length; j++) {
    if (!fragment[j].isSpace || fragment[j - 1]?.isSpace) continue;
    let end = j;
    while (end + 1 < fragment.length && fragment[end + 1].isSpace) end++;
    const run = fragment.slice(j, end + 1);
    const natural = run.reduce((sum, item) => sum + (item.fullWidth ?? item.width), 0);
    const space = glue(natural, run.length, fragment[j].char, fragment[j].size);
    if (Math.abs(space.natural - natural) > EPSILON) glued.set(fragment[j], (fragment[j].fullWidth ?? fragment[j].width) + space.natural - natural);
    if (!(space.stretch > 0)) {
      held.add(fragment[j]);
      if (end + 1 < fragment.length) held.add(fragment[end + 1]);
    }
  }
  // Between two letters: as a letter gap.
  for (let j = 1; j < fragment.length; j++) {
    const [a, b] = [fragment[j - 1], fragment[j]];
    if (a.isSpace || b.isSpace || a.char === b.char) continue;
    if (!(glue(0, 0, b.char, b.size).stretch > 0)) held.add(b);
  }
  const widthOf = (item) => glued.get(item) ?? item.fullWidth ?? item.width;
  // Its padding, if its start or end is here.
  const padStart = fragment.some((item) => item.warichuStart) ? w.paddingStart : 0;
  const padEnd = fragment.some((item) => item.warichuEnd) ? w.paddingEnd : 0;
  let cuts = [];
  for (let j = 1; j < fragment.length; j++) if (breaks.has(fragment[j])) cuts.push(j);
  if (cuts.length < w.lines - 1) {
    cuts = [];
    for (let j = 1; j < fragment.length; j++) if (fragment[j].char !== fragment[j - 1].char) cuts.push(j);
  }
  const bounds = [0, ...cuts, fragment.length];
  const pieces = [];
  for (let n = 0; n + 1 < bounds.length; n++) {
    const [a, b] = [bounds[n], bounds[n + 1]];
    let width = 0;
    for (let j = a; j < b; j++) width += widthOf(fragment[j]);
    let trail = 0;
    for (let j = b - 1; j >= a && fragment[j].isSpace; j--) trail += widthOf(fragment[j]);
    pieces.push({ a, b, width, trail });
  }
  // Its lines at most `width` wide, each filled before the next; with
  // exact, as many as it has lines, or pieces if fewer, so none is empty.
  const fill = (width, exact = false) => {
    const lines = [[]];
    const count = Math.min(w.lines, pieces.length);
    let used = 0;
    for (const [n, piece] of pieces.entries()) {
      const full = used + piece.width - piece.trail > width + EPSILON;
      const needed = exact && pieces.length - n <= count - lines.length;
      if (lines[lines.length - 1].length > 0 && (full || needed)) {
        lines.push([]);
        used = 0;
      }
      lines[lines.length - 1].push(piece);
      used += piece.width;
    }
    return lines;
  };
  let low = Math.max(0, ...pieces.map((piece) => piece.width - piece.trail));
  let high = pieces.reduce((sum, piece) => sum + piece.width, 0);
  if (fill(low).length <= w.lines) high = low;
  for (let n = 0; n < 40 && high - low > 0.001; n++) {
    const middle = (low + high) / 2;
    if (fill(middle).length <= w.lines) high = middle;
    else low = middle;
  }
  const lines = fill(high, true).map((line) => {
    const a = line[0].a;
    let b = line[line.length - 1].b;
    while (b > a && fragment[b - 1].isSpace) b--;
    let width = 0;
    for (let j = a; j < b; j++) width += widthOf(fragment[j]);
    return { a, b, end: line[line.length - 1].b, width };
  });
  const inner = Math.max(0, ...lines.map((line) => line.width));
  const width = padStart + inner + padEnd;
  // Stacked in the middle of the text's em.
  const size = w.base * w.size;
  const em = size * (w.ascender - w.descender);
  const height = lines.length * em + (lines.length - 1) * w.gap;
  const top = (w.base * (w.ascender + w.descender)) / 2 + height / 2;
  const parts = [];
  lines.forEach((line, n) => {
    const dy = top - n * (em + w.gap) - size * w.ascender;
    const extra = inner - line.width;
    const spread = w.align === "full" || (w.align === "justify" && n < lines.length - 1);
    // Spread over the gaps between its clusters that may stretch; with
    // none, as it is.
    const opens = (j) => fragment[j].char !== fragment[j - 1].char && !held.has(fragment[j]);
    let gaps = 0;
    for (let j = line.a + 1; j < line.b; j++) if (opens(j)) gaps++;
    let rx = padStart + (w.align === "center" ? extra / 2 : w.align === "end" ? extra : 0);
    for (let j = line.a; j < line.end; j++) {
      if (spread && gaps > 0 && j > line.a && j < line.b && opens(j)) rx += extra / gaps;
      // A line's trailing spaces: in what's left of the width, so they're
      // never past the warichu's end.
      const own = j < line.b ? widthOf(fragment[j]) : Math.max(Math.min(widthOf(fragment[j]), padStart + inner - rx), 0);
      parts.push({ item: fragment[j], rx: Math.min(rx, padStart + inner), width: own, dy });
      rx += own;
    }
  });
  return {
    kind: "warichu", char: fragment[0].char, width, ascent: top, descent: height - top, size: w.base,
    leading: Math.max(...fragment.map((item) => item.leading ?? 0)), font: fragment[0].font, script: fragment[0].script,
    isSpace: false, warichu: w, parts,
  };
}

// A line's warichu items (warichuItem) as the items of their lines, each
// where it's drawn on the page: right to left for text at an odd level
// (rtlOf), raised or lowered to its line (dy and rise).
function expandWarichu(line, rtlOf) {
  if (!line.items.some((item) => item.kind === "warichu")) return;
  line.items = line.items.flatMap((item) => {
    if (item.kind !== "warichu") return [item];
    const rtl = rtlOf(item);
    return item.parts.map(({ item: part, rx, width, dy }) => ({
      ...part, width, x: rtl ? item.x + item.width - rx - width : item.x + rx,
      dy: (part.dy ?? 0) + dy, rise: (part.rise ?? 0) + dy,
    }));
  });
}

function makeLine(paragraph, items, start, candidate, baseline, span, style, spaceWidth, lead, endHeight, kashidaAt, gapAt, tabs, head = null, warichu = null) {
  const atEnd = lead.atEnd && lead.items.length > 0;
  const leadLength = atEnd ? 0 : lead.items.length;
  // Line items from offset on are the paragraph's from start.
  const offset = leadLength + (head?.length ?? 0);
  let lineItems = [...(atEnd ? [] : lead.items), ...(head ?? []), ...items.slice(start, candidate.end), ...candidate.pre];
  let tailAt = lineItems.length;
  while (tailAt > 0 && lineItems[tailAt - 1].isSpace) tailAt--;
  // Punctuation's aki dropped at the line's edges: its item narrower, an
  // opening bracket's ink moved back to where the item starts.
  if (lead.items.length === 0 && !(lead.space > 0)) {
    let first = 0;
    while (first < tailAt && lineItems[first].isSpace) first++;
    const head = first < tailAt ? headTrimOf(lineItems[first], start, style.cjk) : 0;
    if (head > 0) lineItems[first] = { ...lineItems[first], width: lineItems[first].width - head, dx: (lineItems[first].dx ?? 0) - head };
    const trim = candidate.pre.length === 0 ? candidate.edge?.trim ?? 0 : 0;
    const before = trim > 0 ? candidate.edge.before ?? 0 : 0;
    if (trim > 0 && tailAt > 0) {
      const item = lineItems[tailAt - 1];
      // Aki dropped before its ink too: the ink moved back, and no gap
      // before it to shrink by that aki again.
      lineItems[tailAt - 1] = {
        ...item, width: item.width - trim, ...(before > 0 ? { dx: (item.dx ?? 0) - before, aki: { ...item.aki, before: 0 } } : {}),
      };
    }
  }
  if (atEnd) lineItems.splice(tailAt, 0, ...lead.items);
  const indent = !(lead.space > 0 || lead.items.length > 0) ? []
    : [{ after: atEnd ? tailAt - 1 : leadLength - 1, count: 0, kind: "indent", natural: lead.space, shrink: 0, stretch: 0 }];
  // No letter spacing beside the indent: the space is the gap.
  const fixedGaps = atEnd ? [tailAt - 1] : [leadLength - 1];
  let expansions = [
    ...indent,
    ...wordSpaces(lineItems, style),
    ...(usesLetterSpacing(style) ? letterSpaces(lineItems, style, spaceWidth, fixedGaps) : []),
    ...(usesGlyphExpansions(style) ? glyphExpansions(lineItems, style) : []),
    ...kashidas(lineItems, offset, start, Math.min(candidate.end, start + tailAt - offset), kashidaAt, style),
    ...gaps(lineItems, offset, start, Math.min(candidate.end, start + tailAt - offset), gapAt, style, spaceWidth),
  ];
  // Each warichu's part on the line one item, its lines set (warichuItem).
  if (warichu && lineItems.some((item) => item.warichu)) {
    ({ items: lineItems, expansions } = collapseWarichu(lineItems, expansions, tailAt, warichu));
  }
  const ascent = lineItems.length ? Math.max(...lineItems.map((item) => item.ascent)) : endHeight.ascent;
  const descent = lineItems.length ? Math.max(...lineItems.map((item) => item.descent)) : endHeight.descent;
  const leading = lineItems.length ? Math.max(...lineItems.map((item) => item.leading)) : endHeight.leading;
  // A line with a tab has its own copies of its items, whose widths setTabs sets.
  const tabbed = tabs && lineItems.some((item) => item.kind === "tab");
  if (tabbed) lineItems.forEach((item, k) => { if (item.kind === "tab") lineItems[k] = { ...item }; });
  const line = {
    paragraph,
    start,
    end: candidate.end,
    break: candidate.kind,
    lead: leadLength,
    tail: atEnd ? lead.items.length : 0,
    items: lineItems,
    baseline,
    ascent,
    descent,
    leading,
    span,
    naturalWidth: naturalWidth(lineItems, expansions),
    expansions,
    align: 0,
    pins: [],
    cost: 0,
    penalty: 0,
    fitness: 1,
    meta: {},
    // How punctuation ending it is set: "keep", "drop" or "hang" (endWays).
    edge: candidate.edge?.kind ?? null,
  };
  if (tabbed) {
    line.tabs = tabs;
    setTabs(line);
    line.naturalWidth = naturalWidth(lineItems, expansions);
  }
  return line;
}

// The first tab stop past offset (from the tabs' origin): the paragraph's
// stops and a left one at its left indent, then one every interval; null if
// there's none.
function nextTabStop({ stops, interval, indent }, offset) {
  const stop = stops.find((candidate) => candidate.position > offset + EPSILON);
  if (indent > offset + EPSILON && !(stop && stop.position <= indent + EPSILON)) return { position: indent, align: "left" };
  if (stop) return stop;
  if (!(interval > 0)) return null;
  return { position: (Math.floor(offset / interval + EPSILON) + 1) * interval, align: "left" };
}

// A paragraph's list marker, from style.list (DEFAULT_LIST): { text, align,
// after }, or null if it has none. A numbered one is counted in counts, each
// level's last number.
function listMarkerOf(given, text, counts) {
  if (!given || (given.type !== "bullet" && given.type !== "number") || text.length === 0) return null;
  const list = { ...DEFAULT_LIST, ...given };
  const level = Math.max(Math.floor(list.level) || 1, 1);
  counts.length = Math.min(counts.length, level);
  let marker = String(list.bullet ?? "");
  if (list.type === "number") {
    const n = counts[level - 1] === undefined ? (Number.isFinite(list.start) ? Math.floor(list.start) : 1) : counts[level - 1] + 1;
    counts[level - 1] = n;
    marker = String(list.format ?? "").replaceAll("^#", numberText(n, list.numbers));
  }
  const align = ["left", "center", "right"].includes(list.align) ? list.align : "left";
  return { text: marker, align, after: String(list.after ?? ""), tab: Number.isFinite(list.tab) ? list.tab : null };
}

// A list's number n, written as numbers says (DEFAULT_LIST): letters and
// Roman numerals only from 1 (to 3999 for Roman), digits otherwise.
function numberText(n, numbers) {
  if (numbers === "01") return n >= 0 && n < 10 ? `0${n}` : String(n);
  if ((numbers === "a" || numbers === "A") && n >= 1) {
    let letters = "";
    for (let k = n; k > 0; k = Math.floor((k - 1) / 26)) letters = String.fromCharCode(97 + ((k - 1) % 26)) + letters;
    return numbers === "A" ? letters.toUpperCase() : letters;
  }
  if ((numbers === "i" || numbers === "I") && n >= 1 && n < 4000) {
    let roman = "";
    let k = n;
    for (const [value, digits] of [[1000, "m"], [900, "cm"], [500, "d"], [400, "cd"], [100, "c"], [90, "xc"], [50, "l"], [40, "xl"], [10, "x"], [9, "ix"], [5, "v"], [4, "iv"], [1, "i"]]) {
      for (; k >= value; k -= value) roman += digits;
    }
    return numbers === "I" ? roman.toUpperCase() : roman;
  }
  return String(n);
}

// Sets the width of each tab on the line from the paragraph's tab stops
// (line.tabs: { stops, interval, indent, origin, text }), at natural spacing from the
// span's start, and pins each tab, required, where it is then, and the
// line's start at the span's (line.tabPins), as InDesign sets tabs
// (plan-typesetting.md 2.3): each goes to the first stop past where it
// starts (with a left stop at the left indent; past every stop, the next of
// the left stops interval apart) that
// the text after it, up to the next tab or the line's end, fits before,
// which then starts there, ends there, or has its middle or its first
// align-on character there, as the stop aligns. A tab no stop in the span
// takes is as wide as a space (its unit), with no pin; one ending the line,
// trailing as spaces, has no width. A right indent tab's stop is the span's
// end. A stop's leader goes in line.leaders. PtsSetTabs in the plug-in.
function setTabs(line) {
  const { items, expansions, span } = line;
  line.tabPins = [];
  line.leaders = [];
  const n = items.length;
  const tabs = [];
  items.forEach((item, k) => { if (item.kind === "tab") tabs.push(k); });
  if (tabs.length === 0) return;
  // What the expansions before each item add, at natural spacing, over the
  // items they hold: an expansion after item a holding c is before a + c + 1.
  const added = new Array(n + 1).fill(0);
  for (const e of expansions) {
    let held = 0;
    for (let j = 1; j <= e.count && e.after + j < n; j++) held += items[e.after + j].width;
    const before = Math.max(e.after + e.count + 1, 0);
    if (before <= n) added[before] += e.natural - held;
  }
  let visibleEnd = n;
  while (visibleEnd > 0 && items[visibleEnd - 1].isSpace) visibleEnd--;
  const { origin } = line.tabs;
  const nextStop = (offset) => nextTabStop(line.tabs, offset);
  tabs.forEach((tab, t) => {
    items[tab].width = 0;
    const from = tab + 1;
    if (t + 1 === tabs.length && from >= visibleEnd) return; // ending the line: no width, no pin
    const x = new Array(n + 1);
    x[0] = span.x0 + added[0];
    for (let k = 0; k < n; k++) x[k + 1] = x[k] + items[k].width + added[k + 1];
    const start = x[tab];
    const to = t + 1 < tabs.length ? tabs[t + 1] : visibleEnd;
    const text = x[to] - x[from];
    let stop = items[tab].toEnd ? { position: span.x1 - origin, align: "right" } : nextStop(start - origin);
    let width = null;
    while (stop && origin + stop.position <= span.x1 + EPSILON) {
      let before = 0; // of the text, before where it goes at the stop
      if (stop.align === "center") before = text / 2;
      else if (stop.align === "right") before = text;
      else if (stop.align === "char") {
        before = text;
        const on = stop.char || ".";
        for (let k = from; k < to; k++) {
          if (items[k].char >= 0 && line.tabs.text.startsWith(on, items[k].char)) { before = x[k] - x[from]; break; }
        }
      }
      if (origin + stop.position - before - start >= -EPSILON) {
        width = Math.max(origin + stop.position - before - start, 0);
        break;
      }
      stop = nextStop(stop.position);
    }
    if (width === null) {
      items[tab].width = items[tab].unit ?? 0; // no stop in the span: a space
      return;
    }
    items[tab].width = width;
    if (line.tabPins.length === 0) line.tabPins.push({ at: "start", x: span.x0, required: true });
    line.tabPins.push({ at: "item", item: tab, x: start + width / 2, required: true });
    if (stop.leader) line.leaders.push({ item: tab, leader: stop.leader });
  });
}

// The line's expansions, each with limits: how far the paragraph's
// justification settings let it shrink and stretch. Lines only use their
// natural widths unless a modifier that justifies applies the limits.

function wordSpaces(items, { wordSpacing: { min, desired, max } }) {
  return findExpansions(items, desired).map((e) => {
    // The word spaces in the run, fixed spaces left out; a run with a flush
    // space takes all the stretch.
    let space = 0;
    for (let k = e.after + 1; k <= e.after + e.count; k++) {
      if (items[k].flush) return { ...e, kind: "flush", priority: PRIORITY.flush, stretch: Infinity, limits: { shrink: 0, stretch: Infinity }, fill: true };
      if (!items[k].fixed) space += items[k].width;
    }
    return {
      ...e,
      priority: PRIORITY.space,
      limits: { shrink: space * Math.max(desired - min, 0), stretch: space * Math.max(max - desired, 0) },
    };
  });
}

// Between two letters that aren't in one cluster (a base and its mark, a
// conjunct), and not both in a script whose letters join (Arabic) or hang
// from a headline (Devanagari), where spacing would break the joins or the
// headline. Each in the unit of the letter before it: its font's space
// width.
function letterSpaces(items, { letterSpacing: { min, desired, max } }, spaceWidth, fixedGaps) {
  const expansions = [];
  for (let k = 0; k + 1 < items.length; k++) {
    const [a, b] = [items[k], items[k + 1]];
    if (a.isSpace || b.isSpace || b.width === 0 || (a.char === b.char && b.char >= 0)) continue;
    if (a.kind === "box" || b.kind === "box" || a.kind === "tab" || b.kind === "tab") continue; // an anchored object or a tab isn't a letter
    if (isJoiningScript(a.script) && isJoiningScript(b.script)) continue;
    if (hasHeadline(a.script) && hasHeadline(b.script)) continue;
    if (fixedGaps.includes(k)) continue; // lineStart text's own space is there
    const unit = spaceWidth(a);
    expansions.push({
      after: k, count: 0, kind: "letter", natural: desired * unit, shrink: 0, stretch: 0,
      priority: PRIORITY.letter, unit,
      limits: { shrink: Math.max(desired - min, 0) * unit, stretch: Math.max(max - desired, 0) * unit },
    });
  }
  return expansions;
}

// A kashida before each item kashidaAt names (by its index in the
// paragraph's items), if it and the item before it are on the line: nothing
// at first, stretching up to the style's max, in ems of the letter's size,
// before word spaces do. With the style's kashida off, its limit is 0, unless
// a modifier gives it one (the Kashida modifier).
//
// One inside a ligature (ligature, see kashidaItems) has no limit of the
// style's, which keeps ligatures: only a modifier breaks one. The word's
// best join outside it is its fallback. A word that is one ligature glyph
// (with its marks) has no gap of its own: its kashida holds it, as glyph
// scaling holds a glyph, so it's left out when glyphs are held already.
function kashidas(items, leadLength, start, end, kashidaAt, style) {
  const expansions = [];
  const holdsGlyphs = usesGlyphExpansions(style);
  for (let k = leadLength; k < leadLength + end - start; k++) {
    const here = kashidaAt.get(start + k - leadLength);
    if (!here) continue;
    for (const { ligature, fallback } of here) {
      const count = ligature?.count ?? 0;
      if (count > 0 ? holdsGlyphs || k + count > leadLength + end - start : k === leadLength) continue;
      // Its letter's size, which a modifier gives a limit in ems by: the
      // letter after it, or inside a ligature the ligature's.
      const em = ligature ? items[count > 0 ? k : k - 1].size : items[k].size;
      expansions.push({
        after: k - 1, count, kind: "kashida", natural: ligature?.held ?? 0, shrink: 0, stretch: 0, priority: PRIORITY.kashida, em,
        // The paragraph's own limit, none with its kashida off.
        limits: { shrink: 0, stretch: style.kashida.enabled && !ligature ? style.kashida.max * em : 0 },
        ...(ligature ? { ligature } : {}),
        ...(fallback ? { fallback } : {}),
      });
    }
  }
  return expansions;
}

// A gap before each item gapAt names (by its index in the paragraph's
// items) that's on the line, not at its start, of the kind it names:
// - "word": between two words of a script written without spaces (Thai).
//   Nothing at first, stretching up to the style's wordGap.max ems of the
//   letter after it. With wordGap.distribute, "cluster" too, between two
//   clusters in such a word, the same.
// - "mixed": between a kanji or kana and a Latin letter or digit, with the
//   style's cjk.autospace: MIXED_SPACE's ems of the kanji or kana.
// - "cjk": between two kanji or kana. Nothing at first, stretching up to the
//   style's cjk.max ems of the letter after it.
// - "headline": between two syllables the headline joins (Devanagari).
//   Nothing, and no limit: only a modifier stretches it (Headline), with
//   the headline drawn across it (insertHeadlines).
// - "gap": where a gaps hook asked for one, with no space typed there.
//   Nothing, and no limit: only a modifier's glue widens it (French
//   punctuation spacing, Spacing patterns). Its unit is a space in the font
//   of the character after it.
// And "aki" (akiSpace) beside punctuation with aki.
function gaps(items, leadLength, start, end, gapAt, style, spaceWidth) {
  const expansions = [];
  for (let k = leadLength + 1; k < leadLength + end - start; k++) {
    const kind = gapAt.get(start + k - leadLength);
    if (kind === "word" || kind === "cjk" || (kind === "cluster" && style.wordGap.distribute)) {
      const em = items[k].size;
      const max = kind === "cjk" ? style.cjk.max : style.wordGap.max;
      expansions.push({
        after: k - 1, count: 0, kind, natural: 0, shrink: 0, stretch: 0, priority: PRIORITY[kind], em,
        limits: { shrink: 0, stretch: max * em },
      });
    } else if (kind === "headline") {
      expansions.push({
        after: k - 1, count: 0, kind, natural: 0, shrink: 0, stretch: 0, priority: PRIORITY.headline, em: items[k].size,
        limits: { shrink: 0, stretch: 0 },
      });
    } else if (kind === "gap") {
      expansions.push({
        after: k - 1, count: 0, kind, natural: 0, shrink: 0, stretch: 0, priority: PRIORITY.space,
        em: items[k].size, unit: spaceWidth(items[k], true), limits: { shrink: 0, stretch: 0 },
      });
    } else if ((kind === "mixed-before" || kind === "mixed-after") && style.cjk.autospace) {
      const em = items[kind === "mixed-before" ? k - 1 : k].size;
      const { min, desired, max } = MIXED_SPACE;
      expansions.push({
        after: k - 1, count: 0, kind: "mixed", natural: desired * em, shrink: 0, stretch: 0, priority: PRIORITY.mixed, em,
        limits: { shrink: (desired - min) * em, stretch: (max - desired) * em },
      });
    }
    // Punctuation's aki on either side of the gap: the one after the item
    // before it (not a full stop's, which parts sentences: JLReq 3.8.3), the
    // one before the item after it.
    const before = items[k - 1].aki;
    if (before && before.after > 0 && before.cls !== "stop") expansions.push(akiSpace(k - 1, before.after, before.cls, items[k - 1].size));
    const after = items[k].aki;
    if (after && after.before > 0) expansions.push(akiSpace(k - 1, after.before, after.cls, items[k].size));
  }
  return expansions;
}

// Punctuation's aki in the gap after item k: none at first, shrinking by up
// to the aki, the ink of the punctuation beside it moving into it.
function akiSpace(k, aki, cls, em) {
  return {
    after: k, count: 0, kind: "aki", natural: 0, shrink: 0, stretch: 0, priority: cls === "dot" ? PRIORITY.akiDot : PRIORITY.aki, em,
    limits: { shrink: aki, stretch: 0 },
  };
}

// JLReq's classes of punctuation with aki (3.9): opening brackets (cl-01),
// closing brackets (cl-02), middle dots (cl-05), full stops (cl-06) and
// commas (cl-07), by a character. Others (? and !, cl-04) have none.
function punctuationClass(char) {
  if ("。．｡".includes(char)) return "stop";
  if ("、，､".includes(char)) return "comma";
  if ("・：；･".includes(char)) return "dot";
  if (/[\p{Ps}\p{Pi}]/u.test(char)) return "open";
  if (/[\p{Pe}\p{Pf}]/u.test(char)) return "close";
  return null;
}

// Gives each item that is punctuation with aki item.aki: { before, after,
// cls }, the space beside its ink in its advance, before and after it,
// which the font's halt feature takes out: the item shaped on its own with
// halt, its width less, its ink moved back by the aki before it. Shaped in
// context, with chws, the font may have taken some out already: a full stop
// before a closing bracket has none.
function markAki(items, text, shape, language) {
  const halted = new Map();
  for (const item of items) {
    if (item.kind !== "glyph" || item.char < 0) continue;
    const char = text[item.char];
    const cls = punctuationClass(char);
    if (!cls) continue;
    const key = [char, item.size, JSON.stringify(item.variations ?? null)].join("|");
    if (!halted.has(item.font)) halted.set(item.font, new Map());
    const byFont = halted.get(item.font);
    if (!byFont.has(key)) {
      const shaped = shape({ text: char, style: { font: item.font, fontSize: item.size }, language, features: ["halt"] }, item.variations ?? undefined);
      byFont.set(key, shaped.length === 1 ? shaped[0] : null);
    }
    const half = byFont.get(key);
    if (!half || half.gid !== item.gid || half.width >= item.width - EPSILON) continue;
    const before = Math.max((item.dx ?? 0) - (half.dx ?? 0), 0);
    const after = Math.max(item.width - half.width - before, 0);
    if (before > EPSILON || after > EPSILON) item.aki = { before, after, cls };
  }
  return items;
}

// How much of an opening bracket's aki is dropped when it starts a line
// from item i (0: the paragraph's first): the style's cjk.lineHead.
function headTrimOf(item, i, cjk) {
  if (item?.aki?.cls !== "open" || !(item.aki.before > 0)) return 0;
  if (cjk.lineHead === "half" || (cjk.lineHead === "first-half" && i === 0)) return 0;
  return item.aki.before;
}

// The candidates, each whose line would end with punctuation with aki after
// it (not before a hyphen) made one for each way it may be set there, by the
// style's cjk: keeping its aki, dropping it ("drop", by edge.trim, a middle
// dot's edge.before of it before its ink) or, a
// comma or full stop with cjk.hang, hanging past the line's end (all of its
// width trimmed). In each, edge: { kind, trim, wider, narrowest }: wider is
// how much wider the next wider way is (null for the widest). The narrowest
// comes first, so lines that fit come before those that don't, as the
// composers expect. Only one is allowed for a line (endsAsAllowed).
function endWays(candidates, items, cjk) {
  if (!items.some((item) => item.aki)) return candidates;
  const out = [];
  for (const candidate of candidates) {
    let last = candidate.end - 1;
    while (last >= 0 && items[last].isSpace) last--;
    const item = items[last];
    const aki = candidate.pre.length === 0 && item?.aki;
    if (!aki || aki.cls === "open") {
      out.push(candidate);
      continue;
    }
    const ways = []; // widest first
    const keeps = cjk.lineEnd === "jis" ? aki.cls === "stop" : true;
    const drops = cjk.lineEnd === "jis" ? aki.cls !== "stop" : aki.after > 0;
    if (keeps) ways.push({ kind: "keep", trim: 0 });
    // A middle dot drops its quarters on both sides together (3.1.9): it's
    // solid, or as it is.
    if (drops && aki.after > 0) ways.push(aki.cls === "dot" ? { kind: "drop", trim: aki.after + aki.before, before: aki.before } : { kind: "drop", trim: aki.after });
    if (cjk.hang && (aki.cls === "comma" || aki.cls === "stop") && item.width > 0) ways.push({ kind: "hang", trim: item.width });
    if (ways.length === 0) ways.push({ kind: "keep", trim: 0 });
    const made = ways.map((way, k) => ({
      ...candidate,
      edge: { ...way, wider: k === 0 ? null : way.trim - ways[k - 1].trim, narrowest: k === ways.length - 1 },
    }));
    out.push(...made.reverse());
  }
  return out;
}

// Whether a line ending in one of endWays' ways may end so, natural wide
// in a span width wide: the widest way that fits with its word spaces
// shrunk as far as they may (early, earlyShrink), which JLReq shrinks first
// (3.8.3), or the narrowest if none does (it shrinks more).
function endsAsAllowed(edge, natural, early, width) {
  if (!edge.narrowest && natural - early > width + EPSILON) return false;
  if (edge.wider !== null && natural + edge.wider - early <= width + EPSILON) return false;
  return true;
}

// How far a built line's parts that shrink before punctuation's aki (word
// spaces) may shrink, as glued: fast.js's sums.early.
function earlyShrink(expansions) {
  let total = 0;
  for (const e of expansions) {
    let room = e.count > 0 ? Math.max(e.natural, 0) : Infinity;
    for (const part of [e, ...(e.more ?? [])]) {
      const shrink = Math.min(Math.max(part.shrink ?? 0, 0), room);
      room -= shrink;
      if ((part.priority ?? 0) < PRIORITY.akiDot) total += shrink;
    }
  }
  return total;
}

const HEADLINE_TEXT = /[\p{sc=Deva}\p{sc=Beng}\p{sc=Guru}]/u;

// Whether the headline runs on from the syllable before items[k] into the
// one it starts, in one word: the syllable's last glyph with a width (not a
// mark above) has it at its right edge and items[k] at its left, in the
// same font and size (font.headlineEdges). Not after ध, open on the left.
function headlineJoins(items, k) {
  const [a, b] = [items[k - 1], items[k]];
  if (a.kind !== "glyph" || b.kind !== "glyph" || a.isSpace || b.isSpace || !(b.char > a.char) || !(b.width > 0)) return false;
  if (!hasHeadline(a.script) || !hasHeadline(b.script) || !b.font.headlineEdges) return false;
  let j = k - 1;
  while (j > 0 && !(items[j].width > 0) && items[j - 1].char === a.char) j--;
  const before = items[j];
  if (!(before.width > 0) || before.font !== b.font || before.size !== b.size) return false;
  return before.font.headlineEdges(before.gid, before.script, before.variations).right
    && b.font.headlineEdges(b.gid, b.script, b.variations).left;
}

// The paragraph's gaps that aren't spaces, by the index of the item after
// each: "word" where a line may break (kind "char", from options.lineBreaks)
// between two glyphs in a script written without spaces, "cluster" between
// two of its clusters elsewhere; "headline" between
// two syllables the headline joins (headlineJoins); "cjk" between two kanji
// or kana; "mixed-before" between a kanji or kana and a Latin letter or
// digit after it, "mixed-after" the other way round.
//
// askedGaps(items, gapAt, chars): gapAt and "gap" before each character the
// gaps hooks named, by its index in the text, where that character starts
// a glyph and the one before ends another, neither a space (nor a no-break
// one), and no other gap is there.
function askedGaps(items, gapAt, chars) {
  const wanted = new Set(chars.filter(Number.isInteger));
  const at = new Map(gapAt);
  for (let k = 1; k < items.length; k++) {
    const [a, b] = [items[k - 1], items[k]];
    if (!wanted.has(b.char) || at.has(k) || a.kind !== "glyph" || b.kind !== "glyph" || a.isSpace || b.isSpace || !(b.char > a.char)) continue;
    at.set(k, "gap");
  }
  return at;
}

function gapItems(text, items, candidates) {
  const at = new Map();
  for (const { end, kind } of candidates) {
    const [a, b] = [items[end - 1], items[end]];
    if (kind === "char" && b && a.kind === "glyph" && b.kind === "glyph" && isUnspacedScript(a.script) && isUnspacedScript(b.script)) at.set(end, "word");
  }
  // Between clusters inside a word of those scripts, for wordGap.distribute.
  for (let k = 1; k < items.length; k++) {
    const [a, b] = [items[k - 1], items[k]];
    if (at.has(k) || a.kind !== "glyph" || b.kind !== "glyph" || a.isSpace || b.isSpace || !(b.char > a.char)) continue;
    if (isUnspacedScript(a.script) && isUnspacedScript(b.script) && !/\p{M}/u.test(text[b.char])) at.set(k, "cluster");
  }
  if (HEADLINE_TEXT.test(text)) {
    for (let k = 1; k < items.length; k++) if (headlineJoins(items, k)) at.set(k, "headline");
  }
  if (!/[\p{scx=Hani}\p{scx=Hira}\p{scx=Kana}]/u.test(text)) return at;
  for (let k = 1; k < items.length; k++) {
    const [a, b] = [items[k - 1], items[k]];
    if (a.kind !== "glyph" || b.kind !== "glyph" || !(b.char > a.char) || at.has(k)) continue;
    // The character just before b's, which ends a's cluster.
    const last = b.char - (b.char >= 2 && /[\uDC00-\uDFFF]/.test(text[b.char - 1]) ? 2 : 1);
    const before = cjkClassAt(text, last);
    const after = cjkClassAt(text, b.char);
    if (before === "cjk" && after === "cjk") at.set(k, "cjk");
    else if (before === "cjk" && after === "western") at.set(k, "mixed-before");
    else if (before === "western" && after === "cjk") at.set(k, "mixed-after");
  }
  return at;
}

// The paragraph's kashidas, by the index of the item each goes before (or
// holds, see below): a list of { ligature?, fallback? } (most have one,
// plain).
//
// Each word's best join (arabic.js) the font allows: its letter must start
// a glyph of its own (not inside a ligature glyph) that the shaper didn't
// mark noTatweel (inside a ligature of separate glyphs, or a contextual
// form); a word whose best join isn't allowed takes its next best.
//
// A word whose best join by the rules alone is inside a ligature also gets
// a kashida there, with ligature: { width, start, end, glyphs, gap, count,
// held }, the word text[start, end) shaped as if a tatweel were typed at
// that join (unligated()). A modifier may break the ligature (the Kashida
// modifier's Ligatures: Break); its kashida is then off (fallback: true).
// Where it goes doesn't change how the word is drawn, which is made anew,
// only that it must be inside the word, on any line the word is: at the
// join, if it's between two glyphs; else before the ligature glyph, or
// after it if it starts the word. A word that is the ligature glyph alone
// (في, in many fonts) has no gap inside: the kashida holds its count items,
// held wide.
function kashidaItems(text, items, reshape) {
  const first = new Map();
  items.forEach((item, j) => {
    if (j > 0 && item.char !== items[j - 1].char && !first.has(item.char)) first.set(item.char, j);
  });
  const allowed = (char) => first.has(char) && !items[first.get(char)].noTatweel;
  const at = new Map();
  const add = (j, kashida) => {
    if (!at.has(j)) at.set(j, []);
    at.get(j).push(kashida);
    return kashida;
  };
  const kept = new Map();
  for (const point of kashidaPoints(text, allowed)) kept.set(point.start, add(first.get(point.char), {}));
  for (const point of kashidaPoints(text)) {
    if (allowed(point.char)) continue; // the best join is the one kept
    const ligature = unligated(text, items, point, reshape);
    if (!ligature) continue;
    // The word's items, lo to hi, and the glyph holding the join's first
    // letter, with its marks: g to h.
    const lo = items.findIndex((item) => item.char >= point.start);
    let hi = lo;
    while (hi < items.length && items[hi].char < point.end) hi++;
    let g = items.findIndex((item, j) => j >= lo && item.char >= point.char);
    if (g < 0) g = hi;
    const split = g < hi && items[g].char === point.char && g > lo;
    if (!split) {
      g--;
      while (g > lo && items[g - 1].char === items[g].char) g--;
    }
    let h = g + 1;
    while (h < hi && items[h].char === items[g].char) h++;
    if (split || g > lo) add(g, { ligature });
    else if (h < hi) add(h, { ligature });
    else add(lo, { ligature: { ...ligature, count: hi - lo, held: items.slice(lo, hi).reduce((sum, item) => sum + item.width, 0) } });
    if (kept.has(point.start)) kept.get(point.start).fallback = true;
  }
  return at;
}

// A word with a tatweel typed at a kashida point's join, which the font
// makes a ligature of, or of a contextual form: { width, start, end,
// glyphs, gap }. glyphs are the word's, so shaped, without the tatweel, char
// indexing text; the tatweel goes before glyphs[gap]. width: how much wider
// they are than the word's own items. Null for a word in more than one font
// or size, or if the font has no tatweel.
function unligated(text, items, { char, start, end }, reshape) {
  const own = items.filter((item) => item.char >= start && item.char < end);
  if (own.length === 0 || own.some((item) => item.font !== own[0].font || item.size !== own[0].size)) return null;
  const at = char - start;
  const word = text.slice(start, end);
  const shaped = reshape(`${word.slice(0, at)}ـ${word.slice(at)}`, { font: own[0].font, fontSize: own[0].size, leading: own[0].leading });
  if (!shaped.some((item) => item.char === at && item.gid !== 0 && item.width > 0)) return null;
  const glyphs = shaped.filter((item) => item.char !== at).map((item) => ({
    ...item, char: start + (item.char > at ? item.char - 1 : item.char),
  }));
  const widthOf = (list) => list.reduce((sum, item) => sum + item.width, 0);
  return {
    width: widthOf(glyphs) - widthOf(own), start, end, glyphs, gap: glyphs.filter((item) => item.char < char).length,
  };
}

// A chosen line's kashidas, as tatweel glyphs set in their gaps, each as
// wide as its gap: items added after paragraphEnd, so hooks never see them,
// and before reordering and flipping, which move them with their letters.
// Then spreadKashidas makes each copies. Expansions after them move along.
// reversed(item): whether the item is already where a reversed run puts it
// (a line solved in visual order).
function insertKashidas(line, tatweelOf, reversed) {
  if (!line.kashidas) return;
  // Words a kashida breaks the ligature of set unligated first, from the
  // line's end, moving the kashidas after each along.
  const kashidas = [];
  for (const kashida of [...line.kashidas].sort((a, b) => b.after - a.after)) {
    if (!kashida.ligature) {
      kashidas.push(kashida);
      continue;
    }
    const { after, width, moved, end } = unligateWord(line, kashida, reversed);
    for (const later of kashidas) if (later.after >= end - 1) later.after += moved;
    kashidas.push({ after, width });
  }
  const { items } = line;
  const added = []; // by the item they follow, in order
  for (const { after, width } of kashidas.sort((a, b) => a.after - b.after)) {
    if (!(width > 0.01)) continue;
    const before = items[after];
    const tatweel = tatweelOf(before);
    if (!tatweel) continue; // the font has none: the gap stays
    added.push({
      after,
      item: {
        ...tatweel, char: -1, kashida: true, script: before.script, leading: before.leading,
        // In the gap, before whichever of the two is further right: the next
        // item, or this one in a run that was reversed.
        x: Math.max(before.x, items[after + 1].x) - width, drawnWidth: width, scaleX: width / tatweel.width,
      },
    });
  }
  if (added.length === 0) return;
  insertAfter(line, added);
}

// A line's stretched headline joins ({ before, next, width }: the letters
// on either side and how wide it is), each as a bar across its gap at the
// headline's height in their font (font.headline): an item of kind "rule",
// { x, width, bottom, top }, bottom and top above the baseline. Added once
// the line is where it's drawn, reordered and flipped, after the letter
// before it; the gap is beside the next letter, on whichever side of it the
// letter before is.
function insertHeadlines(line, joins) {
  delete line.headlines;
  const { items } = line;
  const added = [];
  for (const { before, next, width } of joins) {
    const band = before.font.headline?.(before.script, before.variations);
    const after = items.indexOf(before);
    if (!band || after < 0) continue;
    const unit = before.size / before.font.upem;
    added.push({
      after,
      item: {
        kind: "rule", headline: true, char: -1, font: before.font, size: before.size, script: before.script, leading: before.leading,
        x: next.x >= before.x ? next.x - width : next.x + (next.drawnWidth ?? next.width), width, drawnWidth: width,
        bottom: band.bottom * unit, top: band.top * unit, ascent: band.top * unit, descent: 0, isSpace: false,
        ...(before.baselineShift ? { baselineShift: before.baselineShift } : {}),
      },
    });
  }
  if (added.length > 0) insertAfter(line, added.sort((a, b) => a.after - b.after));
}

// A word a kashida breaks the ligature of (ligature, see kashidaItems), its
// items replaced by its unligated glyphs, set across what the word and its
// kashida had: the glyphs at their widths, the rest the tatweel's gap. The
// line's expansions move along. { after, width }: the kashida's new item
// before it and its tatweel's width; moved: how many items more the line
// has, after the word's old end (end, the index past its last item).
function unligateWord(line, { after, count, width, ligature: { start, end, glyphs, gap } }, reversed) {
  const { items } = line;
  const right = (item) => item.x + (item.drawnWidth ?? item.width);
  // The word's items, lo to hi, and where it and its gap are, set in the
  // text's order from the left, or from the right in a run already
  // reversed: one the kashida holds is as wide as the kashida, from its
  // first item.
  let lo, hi, forward, x0, x1;
  if (count > 0) {
    [lo, hi] = [after + 1, after + 1 + count];
    forward = !reversed(items[lo]);
    x0 = items[lo].x;
    x1 = x0 + width;
  } else {
    const inWord = (item) => item.char >= start && item.char < end;
    lo = after;
    while (lo > 0 && inWord(items[lo - 1])) lo--;
    hi = after + 1;
    while (hi < items.length && inWord(items[hi])) hi++;
    forward = items[after + 1].x >= items[after].x;
    const gapStart = forward ? right(items[after]) : items[after].x - width;
    const own = items.slice(lo, hi);
    x0 = Math.min(gapStart, ...own.map((item) => item.x));
    x1 = Math.max(gapStart + width, ...own.map(right));
  }
  const leading = items[lo].leading;
  const tatweel = Math.max(x1 - x0 - glyphs.reduce((sum, item) => sum + item.width, 0), 0);
  let cursor = forward ? x0 : x1;
  const set = glyphs.map((glyph, k) => {
    if (k === gap) cursor += forward ? tatweel : -tatweel;
    const x = forward ? cursor : cursor - glyph.width;
    cursor += forward ? glyph.width : -glyph.width;
    return { ...glyph, leading, x };
  });
  items.splice(lo, hi - lo, ...set);
  const moved = set.length - (hi - lo);
  const newAfter = lo + gap - 1;
  for (const e of line.expansions) {
    if (e.kind === "kashida" && e.after === after && e.ligature) {
      if (count > 0) e.count = set.length;
      else e.after = newAfter;
    } else if (e.after >= hi - 1) e.after += moved;
    else if (e.after >= lo) e.after = Math.min(e.after, lo + set.length - 1);
  }
  return { after: newAfter, width: tatweel, moved, end: hi };
}

// A line's tatweels, once it's reordered and flipped to where it's drawn,
// each as copies of itself at its own width, overlapping evenly, as the
// font's own tatweels join: a tatweel's ends are drawn to meet a letter's or
// another tatweel's (rounded, or cut at an angle), and stretching one would
// stretch its ends too, out past the letters. A gap narrower than a tatweel
// keeps one, narrowed to fit (narrowTatweel). A glyph is drawn rightwards from its x, so
// each copy reaches over the slot to its right, and the rightmost, a whole
// tatweel wide, ends at the gap's end. Copies are in the text's order:
// right to left if the letter before the gap is to its right.
function spreadKashidas(line) {
  const { items } = line;
  const added = [];
  items.forEach((item, k) => {
    if (item.kashida && item.scaleX < 1) narrowTatweel(item);
    if (!item.kashida || item.scaleX <= 1) return;
    const copies = tatweelCopies(item.drawnWidth, item.width).map(({ offset, slot, scaleX }) => ({
      ...item, x: item.x + offset, drawnWidth: slot, scaleX,
    }));
    if (items[k - 1].x > item.x) copies.reverse();
    Object.assign(item, copies[0]);
    for (const copy of copies.slice(1)) added.push({ after: k, item: copy });
  });
  if (added.length > 0) insertAfter(line, added);
}

// A tatweel narrowed into a gap narrower than itself: only its body narrows.
// The ink past either side of its advance, which the font draws to reach
// into the letters it joins, stays as wide; narrowed with the rest, it would
// leave a notch. (IBM Plex Sans Arabic's tatweel and joining letters each
// reach 20 units into the letter to their left, filling a notch cut into
// its end.) Its x stays; dx moves the narrowed outline so its left ink
// lands where it would unnarrowed.
function narrowTatweel(item) {
  const ink = item.font.glyphInk?.(item.gid, item.variations);
  if (!ink) return;
  const unit = item.size / item.font.upem;
  const [left, right] = [ink.left * unit, ink.right * unit];
  const reach = item.drawnWidth - left + (right - item.width); // the ink's width once narrowed
  if (!(right > left) || !(reach > 0)) return;
  item.scaleX = Math.min(reach / (right - left), 1);
  item.dx = (item.dx ?? 0) + left * (1 - item.scaleX);
}

// Items added to a line, each { after, item } after the item at after, in
// order; the line's expansions move along.
// Each tab's leader (line.leaders, from setTabs), shaped in the tab's font
// and repeated across it where a copy fits whole, on a grid of the leader's
// width from the tabs' origin, so leaders on lines one under another line
// up, as InDesign's do. Added after the tab, as items of no character
// (char -1) marked leader.
function insertLeaders(line, shapeText) {
  const added = [];
  for (const { item: k, leader } of line.leaders) {
    const tab = line.items[k];
    const glyphs = shapeText(leader, { font: tab.font, fontSize: tab.size, leading: tab.leading });
    const unit = glyphs.reduce((sum, glyph) => sum + glyph.width, 0);
    if (!(unit > 0)) continue;
    const { origin } = line.tabs;
    const end = tab.x + tab.width;
    for (let at = origin + Math.ceil((tab.x - origin) / unit - 1e-9) * unit; at + unit <= end + EPSILON; at += unit) {
      let x = at;
      for (const glyph of glyphs) {
        added.push({ after: k, item: { ...glyph, char: -1, leader: true, x, baselineShift: tab.baselineShift } });
        x += glyph.width;
      }
    }
  }
  if (added.length > 0) insertAfter(line, added);
}

function insertAfter(line, added) {
  const { items } = line;
  const all = [];
  for (let k = 0, a = 0; k < items.length; k++) {
    all.push(items[k]);
    for (; a < added.length && added[a].after === k; a++) all.push(added[a].item);
  }
  items.splice(0, items.length, ...all);
  // Each expansion moves along by the tatweels before the item it follows.
  for (const e of line.expansions) {
    let before = 0;
    while (before < added.length && added[before].after < e.after) before++;
    e.after += before;
  }
}

// The tatweels that fill a gap of a width, each tatweel a given width
// wide: as few as cover it, overlapping evenly, at their own width; one,
// narrowed, if the gap is narrower. Each is { offset, slot, scaleX }: where
// its slot starts from the gap's left, and how wide it is. The slots tile
// the gap from left to right, the last a whole tatweel's.
export function tatweelCopies(width, tatweelWidth) {
  const count = Math.max(Math.ceil(width / tatweelWidth - 1e-9), 1);
  if (count === 1) return [{ offset: 0, slot: width, scaleX: Math.min(width / tatweelWidth, 1) }];
  const step = (width - tatweelWidth) / (count - 1);
  return Array.from({ length: count }, (_, k) => ({
    offset: k * step, slot: k < count - 1 ? step : tatweelWidth, scaleX: 1,
  }));
}

// Each glyph as an expansion holding itself: a width-axis part, then a glyph
// scaling part.
function glyphExpansions(items, { glyphScaling: { min, desired, max } }) {
  const expansions = [];
  items.forEach((item, k) => {
    if (item.isSpace || item.width === 0 || item.kind === "box" || item.kind === "tab") return;
    const range = item.widthRange ?? { min: item.width, max: item.width };
    expansions.push({
      after: k - 1, count: 1, kind: "glyph", natural: item.width * desired, shrink: 0, stretch: 0,
      priority: PRIORITY.width, more: [{ priority: PRIORITY.scale, shrink: 0, stretch: 0 }],
      limits: {
        shrink: Math.max(item.width - range.min, 0) * desired,
        stretch: Math.max(range.max - item.width, 0) * desired,
        more: [{
          priority: PRIORITY.scale,
          shrink: range.min * Math.max(desired - min, 0),
          stretch: range.max * Math.max(max - desired, 0),
        }],
      },
    });
  });
  return expansions;
}

// A tentative line's copy, as evaluated, for another node at its baseline.
// Its items and expansions are shared unless deep: while lines are composed,
// only applySolution changes them, setting the same positions in each copy,
// and lineEnd hooks, which may change anything.
function copyLine(line, baseline, span, deep) {
  return {
    ...line, baseline, span, meta: { ...line.meta },
    ...(deep ? { items: line.items.map((item) => ({ ...item })), expansions: line.expansions.map((e) => ({ ...e })), pins: [...line.pins] } : {}),
  };
}

// A composed line as the caller gets it from the cache: its own items,
// expansions, pins, span and meta, so changing them changes no other copy.
function copyComposed(line) {
  return {
    ...line, span: { ...line.span }, meta: copyMeta(line.meta), pins: line.pins.map((pin) => ({ ...pin })),
    items: line.items.map((item) => ({ ...item })), expansions: line.expansions.map((e) => ({ ...e })),
    ...(line.decorations ? { decorations: line.decorations.map((shape) => ({ ...shape })) } : {}),
  };
}

// A line's meta, each of its notes cloned; one that can't be (an item with
// its font, a function: meta may hold what a hook likes) is shared.
function copyMeta(meta) {
  const copy = {};
  for (const [key, value] of Object.entries(meta)) {
    if (value === null || typeof value !== "object") {
      copy[key] = value;
      continue;
    }
    try {
      copy[key] = structuredClone(value);
    } catch {
      copy[key] = value;
    }
  }
  return copy;
}

// A paragraph's style for its key in the cache: fonts by id.
// Composer settings as given, each checked, the rest the defaults.
function composerSettingsOf({ looseness, emergencyStretch, demerits } = {}) {
  const number = (value, fallback) => (Number.isFinite(value) ? value : fallback);
  const d = { ...DEFAULT_DEMERITS };
  for (const key of Object.keys(d)) d[key] = number(demerits?.[key], d[key]);
  return {
    looseness: Math.trunc(number(looseness, 0)),
    emergencyStretch: Math.max(number(emergencyStretch, 0), 0),
    demerits: d,
  };
}

function styleKey(style, cache) {
  return JSON.stringify(style, (key, value) => {
    if (key === "font") return cache.id(value);
    if (key === "fallbackFonts") return value.map((font) => cache.id(font));
    return value;
  });
}

// Makes object[key] note in reads[key] when it's read or set, until settled.
function watch(object, key, value, reads) {
  Object.defineProperty(object, key, {
    get() { reads[key] = true; return value; },
    set(v) { reads[key] = true; value = v; },
    enumerable: true, configurable: true,
  });
}

function settle(object, key, reads) {
  const read = reads[key];
  const value = object[key];
  reads[key] = read;
  Object.defineProperty(object, key, { value, writable: true, enumerable: true, configurable: true });
}

// A line's ctx: the paragraph's base and the line's own fields. Reading
// lineIndex is noted in reads, reading paragraphIndex by onIndex.
class LineContext {
  #lineIndex;
  #paragraphIndex;
  #reads;
  #onIndex;
  constructor(base, { lineIndex, ...fields }, isLastLine, paragraphIndex, reads, onIndex) {
    Object.assign(this, base, fields);
    this.isLastLine = isLastLine;
    this.#lineIndex = lineIndex;
    this.#paragraphIndex = paragraphIndex;
    this.#reads = reads;
    this.#onIndex = onIndex;
  }

  get lineIndex() {
    this.#reads.lineIndex = true;
    return this.#lineIndex;
  }

  get paragraphIndex() {
    this.#onIndex();
    return this.#paragraphIndex;
  }
}

// A tried line as align, rag and pins see it (plan-performance.md 5.8): its
// span, natural width, its expansions' shrink and stretch, where the next
// line starts in the text and its rag settings, but no items or
// expansions, so the engine can make it from a line's sums without building
// it. Reading its baseline or paragraph is noted in reads; its align is
// asked for (alignOf) when first read.
class LightLine {
  #baseline;
  #paragraph;
  #reads;
  #alignOf;
  #ctx;
  #align;
  constructor(span, naturalWidth, shrink, stretch, endChar, baseline, paragraph, reads, alignOf, ctx) {
    this.span = span;
    this.naturalWidth = naturalWidth;
    this.shrink = shrink;
    this.stretch = stretch;
    // Its word spaces' natural width and stretch, and those of the
    // expansions that may overstretch, which share what's past the line's
    // stretch by their stretch (solver.js); stretch without limit left out.
    this.spaces = { natural: 0, stretch: 0 };
    this.soft = { natural: 0, stretch: 0 };
    this.endChar = endChar;
    this.ragZone = undefined;
    this.ragTarget = undefined;
    this.ragLastLine = false;
    this.#baseline = baseline;
    this.#paragraph = paragraph;
    this.#reads = reads;
    this.#alignOf = alignOf;
    this.#ctx = ctx;
  }

  get baseline() {
    this.#reads.baseline = true;
    return this.#baseline;
  }

  get paragraph() {
    this.#reads.paragraph = true;
    return this.#paragraph;
  }

  get align() {
    this.#align ??= this.#alignOf(this, this.#ctx);
    return this.#align;
  }
}

// An anchor pin on a built line, as a pin on the word space or the item it
// holds: of those on the line, the one whose natural center is nearest the
// share pin.near of the line's natural width, the first of equals. Null if
// the line has none, or for another pin.
function anchoredOn(line, pin, text) {
  if (pin.at !== "space" && pin.at !== "letter") return null;
  const { items, expansions } = line;
  const spaces = pin.at === "space";
  // Its first character, one outside the Basic Multilingual Plane (an
  // emoji) whole: matched against as many code units of the text.
  const letter = spaces ? "" : [...String(pin.letter ?? "")][0] ?? "";
  if (!spaces && !letter) return null;
  const normalize = (value) => (pin.matchCase ? value : value.toLowerCase());
  const target = normalize(letter);
  const middle = line.naturalWidth * Math.min(Math.max(Number(pin.near) || 0, 0), 1);
  let best = -1;
  let bestDistance = Infinity;
  eachNaturalCenter(line, (item, expansion, center) => {
    const matches = spaces
      ? expansion >= 0 && expansions[expansion].count > 0 && items[expansions[expansion].after + 1].isSpace
      : item >= 0 && items[item].char >= 0 && normalize(text.slice(items[item].char, items[item].char + letter.length)) === target;
    if (!matches) return;
    const distance = Math.abs(center - middle);
    if (distance < bestDistance) {
      best = spaces ? expansion : item;
      bestDistance = distance;
    }
  });
  if (best < 0) return null;
  const { near, letter: _letter, matchCase, ...rest } = pin;
  return spaces ? { ...rest, at: "expansion", expansion: best } : { ...rest, at: "item", item: best };
}

// options.checkFast: a line measured on the fast path against the same line
// built, glued, pinned and solved: the same fitness, feasibility, dropped
// pins and height, and a cost within a billionth.
function checkFast(measured, line, { solution, fits }, where) {
  const general = {
    cost: solution.cost.total, glue: solution.cost.glue, fitness: solution.fitness, feasible: fits, dropped: solution.dropped.length > 0,
    unused: solution.unused, ascent: line.ascent, leading: line.leading,
  };
  // Costs from running totals may differ in their last bits (fast.js).
  const close = (a, b) => Object.is(a, b) || Math.abs(a - b) <= 1e-9 * Math.max(1, Math.abs(a), Math.abs(b));
  for (const key of Object.keys(general)) {
    if (key === "cost" || key === "glue" || key === "unused" ? close(general[key], measured[key]) : Object.is(general[key], measured[key])) continue;
    const { paragraphIndex, i, candidate, span } = where;
    throw new Error(`Fast path differs on ${key}: ${measured[key]}, solver ${general[key]}. `
      + `Paragraph ${paragraphIndex}, items ${i} to ${candidate.end} (${candidate.kind}), span ${span.x0} to ${span.x1}; `
      + `fast ${JSON.stringify(measured)}, solver ${JSON.stringify(general)}`);
  }
}

// Positions, pins and cost: what lineEnd may read. The paragraph composer
// applies this to every tentative line it may choose, so it's kept small.
// A line's own copies of its items, to place: a tentative line's are the
// paragraph's, which aren't changed (modifiers/README.md, Rules).
function ownItems(line) {
  line.items = line.items.map((item) => ({ ...item, x: 0 }));
}

// A solution with positions: as it is, or placed (evaluateLine's are
// costs only until then).
function placed(solution) {
  return solution.xs ? solution : solution.place();
}

function applySolution(line, solution, penalty) {
  line.items.forEach((item, k) => { item.x = solution.xs[k]; });
  if (solution.visual) line.solvedVisually = true;
  line.pins = solution.kept.map(({ id, key, pos, ...pin }) => pin);
  line.cost = solution.cost.total;
  line.penalty = penalty;
  line.fitness = solution.fitness;
}

// For a chosen line: each glyph's axis value and scale, and the meta.
function describe(line, solution, style) {
  const penalty = line.penalty;

  // A glyph expansion's width-axis part sets the glyph's axis value, its
  // scaling part the horizontal scale on top.
  const axis = style.widthAxis;
  const scales = [];
  const axisValues = [];
  line.expansions.forEach((e, i) => {
    if (e.kind !== "glyph") return;
    const item = line.items[e.after + 1];
    // A part a hook took off changed nothing.
    const [byAxis = 0, byScale = 0] = solution.parts[i];
    const desired = style.glyphScaling.desired;
    const advance = item.width + byAxis / desired;
    if (axis && item.widthRange) {
      const { shrink, stretch } = e.limits;
      const value = byAxis >= 0
        ? axis.desired + (stretch > 0 ? byAxis / stretch : 0) * (axis.max - axis.desired)
        : axis.desired - (shrink > 0 ? -byAxis / shrink : 0) * (axis.desired - axis.min);
      item.variations = { ...item.variations, wdth: value };
      axisValues.push(value);
    }
    // On top of the run's horizontal scale, which its width already has;
    // the meta is justification's alone.
    const scale = advance > 0 ? (advance * desired + byScale) / advance : 1;
    item.scaleX = (item.horizontalScale ?? 1) * scale;
    item.drawnWidth = solution.widths[i];
    scales.push(scale);
  });

  // Meta: each means of justification the line has, when it can vary.
  const flexible = (e) => e.shrink > 0 || e.stretch > 0 || e.overstretch || (e.more ?? []).some((p) => p.shrink > 0 || p.stretch > 0);
  const average = (values) => values.reduce((sum, v) => sum + v, 0) / values.length;
  // Word spaces' widths over their natural widths at 100%; letter spacing's
  // average, in its units; kashidas with a width, to be drawn
  // (insertKashidas), and their total; gaps' averages, in ems. In one pass, in the expansions' order.
  const desired = style.wordSpacing.desired;
  const words = { width: 0, natural: 0, flexible: false };
  const letters = { sum: 0, count: 0, shown: false };
  const kashidas = { total: 0, flexible: false, drawn: [] };
  const gapsOf = () => ({ sum: 0, count: 0, flexible: false });
  const ems = { word: gapsOf(), mixed: gapsOf(), cjk: gapsOf() };
  ems.cluster = ems.word; // Thai Distributed's gaps inside words count as word gaps
  const headlines = { ...gapsOf(), drawn: [] };
  let aki = 0;
  line.expansions.forEach((e, i) => {
    const width = solution.widths[i];
    if (e.kind === "space" || e.kind === "sentence") {
      words.width += width;
      words.natural += e.natural / desired;
      words.flexible ||= flexible(e);
    } else if (e.kind === "letter") {
      letters.sum += e.unit > 0 ? width / e.unit : 0;
      letters.count++;
      letters.shown ||= flexible(e) || e.natural !== 0;
    } else if (e.kind === "kashida") {
      // Its tatweel: what's past its natural width, which is the unligated
      // word's extra width, or the width of a word it holds. One breaking a
      // ligature is drawn even with no tatweel: its word is set unligated.
      // One holding a word it doesn't break has nowhere to go.
      const tatweel = width - e.natural;
      if (e.unligate) kashidas.drawn.push({ after: e.after, count: e.count, width, ligature: e.ligature });
      else if (tatweel > 0.01 && e.count === 0) kashidas.drawn.push({ after: e.after, width: tatweel });
      kashidas.total += tatweel;
      kashidas.flexible ||= flexible(e);
    } else if (e.kind === "aki") {
      aki -= e.em > 0 ? width / e.em : 0;
    } else if (e.kind === "headline") {
      if (width > 0.01) headlines.drawn.push({ after: e.after, width });
      headlines.sum += e.em > 0 ? width / e.em : 0;
      headlines.count++;
      headlines.flexible ||= flexible(e);
    } else if (ems[e.kind]) {
      const gaps = ems[e.kind];
      gaps.sum += e.em > 0 ? width / e.em : 0;
      gaps.count++;
      gaps.flexible ||= flexible(e) || e.natural !== 0;
    }
  });
  if (words.flexible) line.meta.wordSpace = words.width / words.natural;
  if (letters.shown) line.meta.letterSpace = letters.sum / letters.count;
  if (kashidas.drawn.length > 0) line.kashidas = kashidas.drawn;
  if (kashidas.flexible) line.meta.kashida = kashidas.total;
  // Gaps between words written without spaces (Thai), Japanese–Western
  // spacing and gaps between kanji and kana: their averages, in ems.
  if (ems.word.flexible) line.meta.wordGap = ems.word.sum / ems.word.count;
  if (ems.mixed.flexible) line.meta.mixedSpace = ems.mixed.sum / ems.mixed.count;
  if (ems.cjk.flexible) line.meta.cjkGap = ems.cjk.sum / ems.cjk.count;
  // The headline's stretch at its joins, their average in ems; those with a
  // width, to be drawn (insertHeadlines).
  if (headlines.flexible) line.meta.headline = headlines.sum / headlines.count;
  if (headlines.drawn.length > 0) line.headlines = headlines.drawn;
  // Punctuation's aki taken out, in ems in all; how punctuation ending it is
  // set, if not as it is.
  if (aki > 1e-9) line.meta.aki = aki;
  if (line.edge === "drop" || line.edge === "hang") line.meta.lineEnd = line.edge;
  if (scales.length > 0 && scales.some((scale) => Math.abs(scale - 1) > 1e-4)) line.meta.glyphScale = average(scales);
  if (axisValues.length > 0) line.meta.wdth = average(axisValues);
  if (solution.dropped.length > 0) {
    line.meta.dropped = solution.dropped.map((pin) => pin.id).join(", ");
  }
  line.meta.cost = solution.cost.total;
  if (penalty !== 0) line.meta.penalty = penalty;
}

// A part's stretch as the solver's model takes it, without limit left out:
// a light line's spaces and soft (fast.js's valuesOf).
function finiteStretch(stretch) {
  const s = Math.max(stretch ?? 0, 0);
  return s === Infinity ? 0 : s;
}

// Sum of item widths, with each expansion at its natural width, trailing
// spaces excluded.
function naturalWidth(items, expansions) {
  let last = items.length - 1;
  while (last >= 0 && items[last].isSpace) last--;
  let width = 0;
  for (let k = 0; k <= last; k++) width += items[k].width;
  for (const e of expansions) {
    for (let j = 1; j <= e.count; j++) width -= items[e.after + j].width;
    width += e.natural;
  }
  return width;
}
