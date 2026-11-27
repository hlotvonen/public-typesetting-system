// Verse centered as a block: every line flush left from one edge, the edge
// set so that a line of a given width would be centered on the measure. The
// same width on every paragraph gives a poem's stanzas, or a book's poems,
// one edge.
//
// A paragraph's verse lines are its text between forced line breaks (Shift-
// Return, in InDesign and in the demo); each is measured with ctx.measure.
// The edge never pushes the longest line past the measure's end, so a line
// that fits flush left still fits. A line that's longer than the measure
// runs over, from the same edge.

const FORCED_BREAK = /[\n\r\v\u2028]/;

export default {
  id: "center-verse",
  name: "Center verse",
  params: {
    width: {
      type: "number", default: 288, min: 0, max: 5000, step: 0.1,
      unit: "length", label: "Center on width",
    },
  },

  align() {
    return 0;
  },

  // The span's start moved in by the inset: indents, a first-line indent and
  // runover lines keep their places relative to the block.
  lineSpan(span, items, ctx, params) {
    const inset = insetOf(ctx, params);
    if (inset <= 0) return span;
    return { x0: Math.min(span.x0 + inset, span.x1), x1: span.x1 };
  },
};

// The paragraph's lines' inset from the start of the measure.
function insetOf(ctx, params) {
  const { left, right } = ctx.style.indents;
  const measure = ctx.frame.width - left - right;
  const most = Math.max(measure - longestLine(ctx, measure), 0);
  return Math.min(Math.max((measure - params.width) / 2, 0), most);
}

// The widest verse line, no wider than the measure, without its trailing
// spaces. Leading spaces count, so a line indented with spaces keeps its
// indent.
function longestLine(ctx, measure) {
  let longest = 0;
  for (const line of ctx.text.split(FORCED_BREAK)) {
    const text = line.trimEnd();
    if (text !== "") longest = Math.max(longest, Math.min(ctx.measure(text), measure));
  }
  return longest;
}
