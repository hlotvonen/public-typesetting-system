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

  // Every line's spaces as Justify's.
  glue(space) {
    applyLimits(space);
    if (isWordSpace(space)) space.overstretch = true;
  },

  // A justified line's ends at the span's; a ragged one's where align puts
  // it at its natural width, required, so its spaces don't shrink and a line
  // too long doesn't fit.
  pins(line, ctx, params) {
    const { x0, x1 } = line.span;
    if (justified(ctx, params)) return [{ at: "start", x: x0 }, { at: "end", x: x1 }];
    const start = x0 + Math.min(Math.max(line.align, 0), 1) * (x1 - x0 - line.naturalWidth);
    return [{ at: "start", x: start, required: true }, { at: "end", x: start + line.naturalWidth, required: true }];
  },

  // Across paragraphs, carries whether an odd number of lines came before,
  // as Alternate rag does; per paragraph, nothing.
  paragraphEnd(lines, ctx, params) {
    if (params.count !== "story") return {};
    return { alternateJustifyOdd: (ctx.state.alternateJustifyOdd === true) !== (lines.length % 2 === 1) };
  },
};

function justified(ctx, params) {
  const offset = params.count === "story" && ctx.state.alternateJustifyOdd ? 1 : 0;
  const odd = (offset + ctx.lineIndex) % 2 === 0; // lineIndex 0 is line 1
  return odd && !ctx.isLastLine;
}
