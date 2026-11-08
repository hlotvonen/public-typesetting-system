// Bidi (UAX #9) for the engine, by bidi-js: what compose() takes as
// options.bidi. Like the shaper and hyphenator, it's passed in, so the
// engine stays pure and a port can use ICU or its host's own.
//
// bidi = {
//   levels(text, direction) → { levels, level },
//     // direction "ltr", "rtl" or "auto"; levels: each UTF-16 unit's
//     // embedding level, after rules up to I and L1 at the text's end;
//     // level: the paragraph's own, 0 or 1
//   trailing(char) → boolean,
//     // whether a character takes the paragraph's level at a line's end
//     // (rule L1: whitespace, isolate and embedding controls)
// }
//
// bidi-js reads one UTF-16 unit at a time, so a character outside the Basic
// Multilingual Plane (Adlam, Hanifi Rohingya) counts as left to right.

import bidiFactory from "https://cdn.jsdelivr.net/npm/bidi-js@1.0.3/dist/bidi.mjs";

const library = bidiFactory();
const TRAILING = new Set(["S", "WS", "B", "LRI", "RLI", "FSI", "PDI", "BN", "LRE", "RLE", "LRO", "RLO", "PDF"]);

export const bidi = {
  levels(text, direction = "ltr") {
    const { levels, paragraphs } = library.getEmbeddingLevels(text, direction === "auto" ? undefined : direction);
    const fallback = direction === "rtl" ? 1 : 0;
    return { levels, level: paragraphs[0]?.level ?? fallback };
  },
  trailing(char) {
    return TRAILING.has(library.getBidiCharTypeName(char));
  },
};
