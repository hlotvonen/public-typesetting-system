import { applyLimits, isWordSpace } from "./util.js";

// Justifies with everything the paragraph's justification settings allow, in
// their order: word spaces, letter spacing, the width axis, glyph scaling.
// When all are at their maximum, word spaces stretch further without limit.
// The line is pinned at both ends. The last line isn't pinned, so it follows
// align (Center, Alternate rag), flush left by default, unless Last line too
// is on: then it's justified as the others.
//
// Arabic lengthens joins with kashida before its word spaces stretch, if the
// paragraph's justification settings turn it on (InDesign's Naskh methods,
// only in its Middle East editions). Kashida, if more than 0, turns it on
// here instead, each join lengthened by at most that many ems of its
// letter's size.
export default {
  id: "justify",
  name: "Justify",
  params: {
    lastLine: { type: "boolean", default: false, label: "Last line too" },
    kashida: { type: "number", default: 0, min: 0, max: 5, step: 0.25, label: "Kashida (em)" },
  },

  glue(space, ctx, params) {
    const kashida = params?.kashida ?? 0;
    if (space.kind === "kashida" && kashida > 0 && space.em > 0) space.limits = { shrink: 0, stretch: kashida * space.em };
    applyLimits(space);
    if (isWordSpace(space)) space.overstretch = true;
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
