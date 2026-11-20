import { applyLimits, overstretches, singleWordAlign, singleWordGlue } from "./util.js";

// Odd lines (1st, 3rd, …) justified, even lines left ragged.
// The last line of a paragraph isn't justified. A justified line without a
// word space is set by the paragraph's Single Word Justification (util.js).
export default {
  id: "alternate-justified-rag",
  name: "Alternate justified–rag",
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
  glue(space, ctx) {
    applyLimits(space);
    if (overstretches(space)) space.overstretch = true;
    singleWordGlue(space, ctx);
  },

  // A justified line's ends at the span's. A ragged one has no pins, so it
  // sits at its natural width where align, or another modifier's pins, put
  // it; but one too long for its span would shrink to fit, so it gets ends
  // at its natural width, required, that can't: it doesn't fit, as it
  // wouldn't with its spaces unglued.
  pins(line, ctx, params) {
    const { x0, x1 } = line.span;
    if (justified(ctx, params)) return [{ at: "start", x: x0 }, { at: "end", x: x1 }];
    if (line.naturalWidth <= x1 - x0) return [];
    return [{ at: "start", x: x0, required: true }, { at: "end", x: x0 + line.naturalWidth, required: true }];
  },

  align(line, ctx, params) {
    return justified(ctx, params) ? singleWordAlign(line, ctx) : undefined;
  },

  // Across paragraphs, carries whether an odd number of lines came before,
  // as Alternate left–right rag does; per paragraph, nothing.
  paragraphEnd(lines, ctx, params) {
    if (params.count !== "story") return {};
    return { alternateJustifiedRagOdd: (ctx.state.alternateJustifiedRagOdd === true) !== (lines.length % 2 === 1) };
  },
};

function justified(ctx, params) {
  const offset = params.count === "story" && ctx.state.alternateJustifiedRagOdd ? 1 : 0;
  const odd = (offset + ctx.lineIndex) % 2 === 0; // lineIndex 0 is line 1
  return odd && !ctx.isLastLine;
}
