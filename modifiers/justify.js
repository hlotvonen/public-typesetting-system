import { applyLimits, isWordSpace } from "./util.js";

// Justifies with everything the paragraph's justification settings allow, in
// their order: word spaces, letter spacing, the width axis, glyph scaling.
// When all are at their maximum, word spaces stretch further, until that's
// as bad as not justifying the line: about 21 times their stretch. Past that,
// the line is left ragged, as a line of one word is.
// The line is pinned at both ends. The last line isn't pinned, so it follows
// align (Center, Alternate left–right rag), flush left by default, unless Last line too
// is on: then it's justified as the others.
//
// Arabic lengthens joins with kashida before its word spaces stretch, if the
// paragraph's justification settings turn it on (InDesign's Naskh methods,
// only in its Middle East editions), or the Kashida modifier does.
export default {
  id: "justify",
  name: "Justify",
  params: {
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(space) {
    applyLimits(space);
    if (isWordSpace(space)) space.overstretch = true;
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
