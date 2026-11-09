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

  glue(line, ctx, params) {
    const kashida = params?.kashida ?? 0;
    for (const e of line.expansions) {
      if (e.kind === "kashida" && kashida > 0 && e.em > 0) e.limits = { shrink: 0, stretch: kashida * e.em };
      applyLimits(e);
      if (isWordSpace(e)) e.overstretch = true;
    }
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params?.lastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },

  // What glue and pins do, for the engine's fast path (fast.js), which
  // works out a line's cost from it without calling them.
  fast(params) {
    return {
      limits: true, overstretch: true, kashida: params?.kashida ?? 0, pins: "edges", lastLine: params?.lastLine ? "pins" : "align",
    };
  },
};
