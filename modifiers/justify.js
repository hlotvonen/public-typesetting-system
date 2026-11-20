import { applyLimits, holdsFlushSpace, overstretches, ragCost, singleWordAlign, singleWordGlue } from "./util.js";

// Justifies with everything the paragraph's justification settings allow, in
// their order: word spaces, letter spacing, the width axis, glyph scaling.
// When all are at their maximum, word spaces stretch further, until they
// would be wider than Rag past (800% of a space by default, about where a
// million's badness puts it with InDesign's 80/100/133% word spacing and
// no letter spacing; util.js's ragCost).
// Past that, the line is left ragged, as a line of one word is; with Rag
// overstretched lines off, never. The line is pinned at both ends. The last
// line isn't pinned, so it follows align (Center, Alternate left–right rag),
// flush left by default, unless Last line too is on, or it holds a flush
// space: then it's justified as the others.
//
// Thai (and Lao, Khmer, Myanmar) widens the gaps between its words after its
// word spaces, which it has few of; Chinese and Japanese widen the spacing
// between kanji or kana and Latin, then the gaps between kanji and kana.
// Those gaps stretch further with the spaces; a line with no word space
// gives up as at first (the solver's DROPPED_PENALTY).
//
// Arabic lengthens joins with kashida before its word spaces stretch, if the
// paragraph's justification settings turn it on (InDesign's Naskh methods,
// only in its Middle East editions), or the Kashida modifier does.
//
// A line without a word space is set by the paragraph's Single Word
// Justification (util.js): its letter spacing stretched past its maximum
// with Full Justify, else at the start, center or end, if it can't be
// justified.
export default {
  id: "justify",
  name: "Justify",
  params: {
    lastLine: { type: "boolean", default: false, label: "Last line too" },
    rag: { type: "boolean", default: true, label: "Rag overstretched lines" },
    ragPast: { type: "number", default: 800, min: 150, max: 2000, step: 10, label: "Rag past word spaces of (%)" },
  },

  glue(space, ctx) {
    applyLimits(space);
    if (overstretches(space)) space.overstretch = true;
    singleWordGlue(space, ctx);
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine && !holdsFlushSpace(line, ctx)) return [];
    // Rag past sets where the line gives up (its pins' limit). Giving up
    // still costs the solver's million, as a line of one word does, and a
    // line set past that costs no more, so a line isn't broken into several
    // ragged ones.
    const limit = ragCost(line, ctx, params?.rag === false ? Infinity : (params?.ragPast ?? 800) / 100);
    const drop = limit === undefined ? {} : { limit };
    return [{ at: "start", x: line.span.x0, ...drop }, { at: "end", x: line.span.x1, ...drop }];
  },

  align(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine && !holdsFlushSpace(line, ctx)) return undefined;
    return singleWordAlign(line, ctx);
  },
};
