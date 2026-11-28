// The demo's named paragraph styles: each { id, name, controls, stack },
// controls the left sidebar's paragraph settings by their ids, as the page
// saves them (numbers as numbers or null, checkboxes as true or false, the
// rest as strings), stack its modifier stack. Each paragraph of the story
// has one, by its id; the sidebar's controls show the one being edited.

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

// A new paragraph style's id and name, neither taken: "Paragraph Style 1"
// and on, or base, then base 2 and on.
export function newParagraphStyle(styles, controls, stack, base = "Paragraph Style") {
  const ids = new Set(styles.map((style) => style.id));
  const names = new Set(styles.map((style) => style.name));
  let n = 1;
  while (ids.has(`ps${n}`)) n++;
  let name = base === "Paragraph Style" ? `${base} 1` : base;
  for (let k = 2; names.has(name); k++) name = `${base} ${k}`;
  return { id: `ps${n}`, name, controls: { ...controls }, stack: copyStack(stack) };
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
    direction: c.direction || "ltr",
    ...(language ? { language } : {}),
    features: String(c.features ?? "").split(/[\s,]+/u).filter(Boolean),
    wordSpacing, letterSpacing, glyphScaling,
    widthAxis: { enabled: c.widthAxis === true, ...triple("wdth", 1) },
    singleWord: c.singleWord || "start",
    indents: { left, right, firstLine, lastLineRight },
    spaceBefore: Math.max(or("spaceBefore", 0), 0),
    spaceAfter: Math.max(or("spaceAfter", 0), 0),
    composer: c.composer || "paragraph",
    tolerance,
    hyphenation: {
      enabled: c.hyphenate !== false, minWord, minBefore, minAfter, limit, penalty, weight: number("hyphenWeight"),
      capitalized: c.hyphenCapitalized !== false,
      lastWord: c.hyphenLastWord !== false,
      zone: Math.max(or("hyphenZone", 0), 0),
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
