import { applyLimits, isWordSpace } from "./util.js";

// Odd lines (1st, 3rd, …) justified, even lines left ragged.
// The last line of a paragraph isn't justified.
export default {
  id: "alternate-justify",
  name: "Alternate justify",
  params: {
    count: {
      type: "select", default: "paragraph",
      options: [
        { value: "paragraph", label: "Per paragraph" },
        { value: "story", label: "Across paragraphs" },
      ],
      label: "Count lines",
    },
  },

  glue(line, ctx, params) {
    if (!justified(ctx, params)) return;
    for (const e of line.expansions) {
      applyLimits(e);
      if (isWordSpace(e)) e.overstretch = true;
    }
  },

  pins(line, ctx, params) {
    if (!justified(ctx, params)) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },

  // Carries the running line count to the next paragraph.
  paragraphEnd(lines, ctx) {
    return { alternateJustifyLines: (ctx.state.alternateJustifyLines ?? 0) + lines.length };
  },
};

function justified(ctx, params) {
  const offset = params.count === "story" ? ctx.state.alternateJustifyLines ?? 0 : 0;
  const odd = (offset + ctx.lineIndex) % 2 === 0; // lineIndex 0 is line 1
  return odd && !ctx.isLastLine;
}
