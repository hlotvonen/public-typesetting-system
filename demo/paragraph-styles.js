// The demo's named paragraph styles: each { id, name, basedOn, controls,
// stack }, controls the left sidebar's paragraph settings by their ids, as
// the page saves them (numbers as numbers or null, checkboxes as true or
// false, the rest as strings), stack its modifier stack. A style based on
// another (basedOn, its id; null for none) has those of its settings that
// differ from that one's, and the rest are that one's, as they change, as
// InDesign's Based On; its stack, null, is that one's too. Each paragraph
// of the story has one, by its id; the sidebar's controls show the one
// being edited, as it looks.

import { editOf } from "./formatting.js";
import { parseTabStops } from "./tab-stops.js";

const newlinesIn = (text, from, to) => {
  let n = 0;
  for (let k = from; k < to; k++) if (text[k] === "\n") n++;
  return n;
};

// The paragraphs' style ids (ids, one for each of old's paragraphs, its
// lines; one missing is null) after an edit turned old into text: a
// paragraph split keeps its style in both halves, paragraphs joined take
// the first one's, as in InDesign. at: where the caret was, or null (editOf's).
export function followParagraphs(ids, old, text, at = null) {
  const count = old.split("\n").length;
  const padded = Array.from({ length: count }, (_, k) => ids[k] ?? null);
  if (old === text) return padded;
  const edit = editOf(old, text, at);
  const first = newlinesIn(old, 0, edit.start);
  const removed = newlinesIn(old, edit.start, edit.oldEnd);
  const inserted = newlinesIn(text, edit.start, edit.newEnd);
  return [...padded.slice(0, first + 1), ...Array(inserted).fill(padded[first]), ...padded.slice(first + removed + 1)];
}

// The paragraphs from start to end in text, by index: { first, last }.
export function paragraphsIn(text, start, end) {
  return { first: newlinesIn(text, 0, start), last: newlinesIn(text, 0, Math.max(start, end)) };
}

// A new paragraph style, based on basedOn (an id) and so like it, all its
// settings that one's: an id and name not taken, "Paragraph Style 1" and on,
// or base, then base 2 and on.
export function newParagraphStyle(styles, basedOn, base = "Paragraph Style") {
  const ids = new Set(styles.map((style) => style.id));
  const names = new Set(styles.map((style) => style.name));
  let n = 1;
  while (ids.has(`ps${n}`)) n++;
  let name = base === "Paragraph Style" ? `${base} 1` : base;
  for (let k = 2; names.has(name); k++) name = `${base} ${k}`;
  return { id: `ps${n}`, name, basedOn: basedOn ?? null, controls: {}, stack: null };
}

// A style and those it's based on, by id: the first based on none, it last;
// a loop (one based on itself, round about) broken where it comes round.
function chainOf(styles, id) {
  const chain = [];
  const seen = new Set();
  for (let style = styles.find((each) => each.id === id); style && !seen.has(style.id); style = styles.find((each) => each.id === style.basedOn)) {
    seen.add(style.id);
    chain.unshift(style);
  }
  return chain;
}

// A style's settings as it looks: defaults, under each of those it's
// based on, under its own.
export const controlsOf = (styles, id, defaults = {}) => Object.assign({}, defaults, ...chainOf(styles, id).map((style) => style.controls));

// A style's modifier stack: its own, or the nearest it's based on's; else fallback.
export function stackOf(styles, id, fallback = []) {
  const own = chainOf(styles, id).reverse().find((style) => Array.isArray(style.stack));
  return own ? own.stack : fallback;
}

// A style's own settings, given all of them as it looks (values) and as
// the one it's based on looks (inherited, or null, based on none): those
// that differ, or all.
export function ownControls(values, inherited) {
  if (!inherited) return { ...values };
  return Object.fromEntries(Object.entries(values).filter(([key, value]) => !Object.is(value, inherited[key])));
}

// The styles a style may be based on: not itself, nor one based on it.
export const basedOnChoices = (styles, id) => styles.filter((style) => !chainOf(styles, style.id).some((each) => each.id === id));

// How many it's based on, round about: 0 for none.
export const depthOf = (styles, id) => chainOf(styles, id).length - 1;

// The styles with one deleted (its id): those based on it are based on the
// one it was, and look as they did, its own settings and stack theirs
// where they had none of their own.
export function withoutParagraphStyle(styles, id) {
  const gone = styles.find((style) => style.id === id);
  if (!gone) return styles;
  return styles.filter((style) => style !== gone).map((style) => (style.basedOn !== id ? style : {
    ...style, basedOn: gone.basedOn ?? null, controls: { ...gone.controls, ...style.controls }, stack: style.stack ?? gone.stack,
  }));
}

// A modifier stack, its entries and their params copied.
export const copyStack = (stack) => (stack ?? []).map((use) => ({ ...use, params: { ...use.params } }));

// The engine's paragraph style from a paragraph style's controls and its
// modifiers (the uses as the engine takes them), its font a name (the
// worker's to load: "fonts/EBGaramond.ttf", or "file:" and a file's name);
// null if a number in it can't be set (a size not above 0, say), as while
// one is being typed.
export function engineStyleOf(controls, modifiers = []) {
  const c = controls ?? {};
  // A range's value is saved as a string.
  const number = (id) => (typeof c[id] === "number" || (typeof c[id] === "string" && c[id].trim() !== "") ? Number(c[id]) : NaN);
  const or = (id, fallback) => (Number.isFinite(number(id)) ? number(id) : fallback);
  const fontSize = number("fontSize");
  const leading = c.autoLeading ? "auto" : number("leading");
  // Auto leading's amount, for the paragraph's auto leading and its runs':
  // 120% if not set (a style saved before it) or not above 0.
  const autoLeading = number("autoLeadingPercent") / 100;
  if (!(fontSize > 0) || (leading !== "auto" && !(leading > 0))) return null;
  // Min, desired and max from three controls, as fractions of their percent.
  const triple = (prefix, scale = 100) => {
    const [min, desired, max] = ["Min", "Desired", "Max"].map((suffix) => number(prefix + suffix) / scale);
    return { min, desired, max };
  };
  const wordSpacing = triple("wordSpace");
  const letterSpacing = triple("letterSpace");
  const glyphScaling = triple("glyphScale");
  if (![wordSpacing, letterSpacing, glyphScaling].every((t) => Object.values(t).every(Number.isFinite))) return null;
  if (!(wordSpacing.desired > 0) || wordSpacing.min < 0 || !(glyphScaling.min > 0)) return null;
  const counts = ["tolerance", "hyphenMinWord", "hyphenMinBefore", "hyphenMinAfter", "hyphenLimit", "hyphenPenalty"].map(number);
  if (counts.some((value) => !(value >= 0))) return null;
  const [tolerance, minWord, minBefore, minAfter, limit, penalty] = counts;
  const [left, right, firstLine, lastLineRight] = ["indentLeft", "indentRight", "indentFirstLine", "indentLastLineRight"].map((id) => or(id, 0));
  const language = String(c.language ?? "").trim();
  return {
    font: c.bundledFont || null,
    fontSize, leading,
    ...(autoLeading > 0 ? { autoLeading } : {}),
    direction: c.direction || "ltr",
    ...(language ? { language } : {}),
    features: String(c.features ?? "").split(/[\s,]+/u).filter(Boolean),
    wordSpacing, letterSpacing, glyphScaling,
    widthAxis: { enabled: c.widthAxis === true, ...triple("wdth", 1) },
    singleWord: c.singleWord || "start",
    indents: { left, right, firstLine, lastLineRight },
    keepWithNext: Math.max(Math.floor(or("keepWithNext", 0)), 0),
    keepLines: c.keepLines === "all" ? "all"
      : c.keepLines === "edges" ? { start: Math.max(Math.floor(or("keepStart", 2)), 1), end: Math.max(Math.floor(or("keepEnd", 2)), 1) } : null,
    spaceBefore: Math.max(or("spaceBefore", 0), 0),
    spaceAfter: Math.max(or("spaceAfter", 0), 0),
    composer: c.composer || "paragraph",
    tolerance,
    hyphenation: {
      enabled: c.hyphenate !== false, minWord, minBefore, minAfter, limit, penalty, weight: number("hyphenWeight"),
      capitalized: c.hyphenCapitalized !== false,
      lastWord: c.hyphenLastWord !== false,
      zone: Math.max(or("hyphenZone", 0), 0),
      // The patterns to hyphenate with, if not the text's language's: a
      // language's tag, or "file:" and the name of the user's own.
      ...(c.hyphenLanguage ? { language: String(c.hyphenLanguage) } : {}),
    },
    tabs: parseTabStops(String(c.tabStops ?? "")).stops,
    tabInterval: Math.max(or("tabInterval", 0), 0),
    list: {
      type: c.listType || "none",
      bullet: c.listBullet ?? "•",
      format: c.listFormat ?? "^#.",
      numbers: c.listNumbers || "1",
      start: or("listStart", 1),
      align: c.listAlign || "left",
      after: { tab: "\t", space: " ", en: " ", none: "" }[c.listAfter] ?? "\t",
      tab: Number.isFinite(number("listTab")) ? number("listTab") : null,
    },
    modifiers,
  };
}
