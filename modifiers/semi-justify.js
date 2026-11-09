import { applyLimits } from "./util.js";

// Semi-justification. Word spaces, letter spacing, the width axis and glyph
// scaling may shrink and stretch within the paragraph's justification
// settings. A line is justified only if that's enough; otherwise its pins are
// dropped and it stays ragged at the desired spacing. The last line is never
// stretched, only shrunk if it has to be, unless Last line too is on: then
// it's set as the others.
export default {
  id: "semi-justify",
  name: "Semi justify",
  params: {
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(line, ctx, params) {
    for (const e of line.expansions) applyLimits(e, { stretch: !ctx.isLastLine || params.lastLine });
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params.lastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },

  // For the engine's fast path (fast.js): Justify's, without its overstretch
  // and kashida. A last line without pins isn't stretched, so the stretch
  // glue leaves out there doesn't change its cost.
  fast(params) {
    return { limits: true, pins: "edges", lastLine: params?.lastLine ? "pins" : "align" };
  },
};
