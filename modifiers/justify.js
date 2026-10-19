import { applyLimits, isWordSpace } from "./util.js";

// Justifies with everything the paragraph's justification settings allow, in
// their order: word spaces, letter spacing, the width axis, glyph scaling.
// When all are at their maximum, word spaces stretch further without limit.
// The line is pinned at both ends. The last line isn't pinned, so it follows
// align (Center, Alternate rag), flush left by default.
export default {
  id: "justify",
  name: "Justify",
  params: {},

  glue(line) {
    for (const e of line.expansions) {
      applyLimits(e);
      if (isWordSpace(e)) e.overstretch = true;
    }
  },

  pins(line, ctx) {
    if (ctx.isLastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
