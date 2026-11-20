import { applyLimits, holdsFlushSpace, overstretches, singleWordAlign, singleWordGlue } from "./util.js";

// Justifies with everything the paragraph's justification settings allow, in
// their order: word spaces, letter spacing, the width axis, glyph scaling.
// When all are at their maximum, word spaces stretch further, until that's
// as bad as not justifying the line: about 21 times their stretch. Past that,
// the line is left ragged, as a line of one word is.
// The line is pinned at both ends. The last line isn't pinned, so it follows
// align (Center, Alternate left–right rag), flush left by default, unless Last line too
// is on, or it holds a flush space: then it's justified as the others.
//
// Thai (and Lao, Khmer, Myanmar) widens the gaps between its words after its
// word spaces, which it has few of; Chinese and Japanese widen the spacing
// between kanji or kana and Latin, then the gaps between kanji and kana.
// Those gaps stretch further with the spaces.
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
  },

  glue(space, ctx) {
    applyLimits(space);
    if (overstretches(space)) space.overstretch = true;
    singleWordGlue(space, ctx);
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine && !holdsFlushSpace(line, ctx)) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },

  align(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine && !holdsFlushSpace(line, ctx)) return undefined;
    return singleWordAlign(line, ctx);
  },
};
