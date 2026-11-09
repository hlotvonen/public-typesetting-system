// A paragraph's last line flush to the end if it's short, less than Shorter
// than of the span's width (half, at 50%), and flush to the start otherwise:
// right and left in left-to-right text, left and right in right-to-left.
// Other lines are left to the rest of the stack. The id keeps its old name,
// as documents keep stacks by id.
//
// Put it above other modifiers that align lines, such as Center: the first
// align in the stack wins. The line's width is at natural spacing, as align
// comes before the line is worked out. Only for a last line no pin holds:
// with Last line too on in Semi or Soft justify, theirs hold it.
export default {
  id: "short-last-right",
  name: "Short last line to end",

  params: {
    shorter: { type: "number", default: 50, min: 0, max: 100, step: 5, label: "Shorter than (% of width)" },
  },

  align(line, ctx, params) {
    if (!ctx.isLastLine) return undefined;
    const width = line.span.x1 - line.span.x0;
    return line.naturalWidth < (params.shorter / 100) * width ? 1 : 0;
  },

  // For the engine's fast path (fast.js): align doesn't change a line's cost.
  fast() {
    return {};
  },
};
