import { applyLimits, holdsFlushSpace, singleWordAlign, singleWordGlue } from "./util.js";

// Semi-justification. Word spaces, letter spacing, the width axis and glyph
// scaling may shrink and stretch within the paragraph's justification
// settings. A line is justified only if that's enough; otherwise its pins are
// dropped and it stays ragged at the desired spacing. The last line is never
// stretched, only shrunk if it has to be, unless Last line too is on: then
// it's set as the others. A last line with a flush space is justified by it.
// A line without a word space is set by the paragraph's Single Word
// Justification (util.js).
export default {
  id: "semi-justify",
  name: "Semi justify",
  params: {
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(space, ctx, params) {
    applyLimits(space, { stretch: !ctx.isLastLine || params.lastLine });
    if (!ctx.isLastLine || params.lastLine) singleWordGlue(space, ctx);
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params.lastLine && !holdsFlushSpace(line, ctx)) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },

  align(line, ctx, params) {
    if (ctx.isLastLine && !params.lastLine && !holdsFlushSpace(line, ctx)) return undefined;
    return singleWordAlign(line, ctx);
  },
};
