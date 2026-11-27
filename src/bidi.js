// Bidi (UAX #9) for the engine, by bidi-js: what compose() takes as
// options.bidi. Like the shaper and hyphenator, it's passed in, so the
// engine stays pure and a port can use ICU or its host's own.
//
// bidi = {
//   levels(text, direction, forced) → { levels, level },
//     // direction "ltr", "rtl" or "auto"; levels: each UTF-16 unit's
//     // embedding level, after rules up to I and L1 at the text's end;
//     // level: the paragraph's own, 0 or 1; forced, optional: ranges
//     // [{ start, end, direction }] whose characters with no direction of
//     // their own (spaces and punctuation) are set as if they had that
//     // one, "ltr" or "rtl" (a run's characterDirection); letters and
//     // digits keep theirs, later ranges win; set: the indices of the
//     // characters set so, a Set
//   forceable(char) → boolean,
//     // whether levels' forced sets a character's direction: one with
//     // none of its own, not a digit or mark (FORCEABLE)
//   trailing(char) → boolean,
//     // whether a character takes the paragraph's level at a line's end
//     // (rule L1: whitespace, isolate and embedding controls)
// }
//
// bidi-js reads one UTF-16 unit at a time, so a character outside the Basic
// Multilingual Plane (Adlam, Hanifi Rohingya) counts as left to right.
//
// bidiOf(library) → bidi, around a bidi-js instance its user imports and
// makes, from wherever it likes:
//
//   import bidiFactory from "bidi-js";
//   const bidi = bidiOf(bidiFactory());
//
// so this file imports nothing from outside PTS. Without options.bidi
// each paragraph is set in one direction, which is all text in one script
// needs: a page that sets only Latin needn't load bidi-js at all.

// Stand-ins of each direction, one UTF-16 unit each, for characters set in
// one (forced): a Latin letter and a Hebrew one.
const STAND_IN = { ltr: "a", rtl: "\u05D0" };
// The kinds of characters set in a forced direction: those with none of
// their own (separators, spaces, other neutrals); not digits (set as
// letters, they'd read the other way), marks (they go with their letter),
// segment and paragraph separators (tabs keep the paragraph's level) or
// the explicit embeddings and isolates.
const FORCEABLE = new Set(["ES", "ET", "CS", "WS", "ON"]);

// The text with each character in a forced range that has no direction of
// its own replaced by its direction's stand-in, unit for unit, so the
// levels are the text's. Each index replaced goes in set.
function forcedText(library, text, forced, set) {
  if (!forced?.length) return text;
  const units = text.split("");
  for (const { start, end, direction } of forced) {
    const stand = STAND_IN[direction];
    if (!stand) continue;
    for (let k = Math.max(start, 0); k < Math.min(end, units.length); k++) {
      const code = text.codePointAt(k);
      const wide = code > 0xffff;
      if (FORCEABLE.has(library.getBidiCharTypeName(String.fromCodePoint(code)))) {
        units[k] = stand;
        set.add(k);
        if (wide && k + 1 < units.length) units[k + 1] = stand;
      }
      if (wide) k++;
    }
  }
  return units.join("");
}

const TRAILING = new Set(["S", "WS", "B", "LRI", "RLI", "FSI", "PDI", "BN", "LRE", "RLE", "LRO", "RLO", "PDF"]);

export function bidiOf(library) {
  return {
    levels(text, direction = "ltr", forced = []) {
      const set = new Set();
      const { levels, paragraphs } = library.getEmbeddingLevels(forcedText(library, text, forced, set), direction === "auto" ? undefined : direction);
      const fallback = direction === "rtl" ? 1 : 0;
      return { levels, level: paragraphs[0]?.level ?? fallback, set };
    },
    forceable(char) {
      return FORCEABLE.has(library.getBidiCharTypeName(char));
    },
    trailing(char) {
      return TRAILING.has(library.getBidiCharTypeName(char));
    },
  };
}
