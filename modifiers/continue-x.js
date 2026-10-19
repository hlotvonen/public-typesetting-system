import { inkExtent } from "./util.js";

// Starts each paragraph's first line at the x where the previous paragraph's
// last line ended, by narrowing that line's span. If not even the first word
// fits there, the span is left as it is.
export default {
  id: "continue-x",
  name: "Continue x",
  params: {
    offset: {
      type: "number", default: 0, min: 0, max: 72, step: 1,
      label: "Offset from previous end (pt)",
    },
  },

  lineSpan(span, items, ctx, params) {
    const previous = ctx.state.continueX;
    if (ctx.lineIndex !== 0 || previous == null) return span;
    const x0 = Math.max(span.x0, previous + params.offset);
    if (firstWordWidth(items) > span.x1 - x0 + 1e-6) return span;
    return { x0, x1: span.x1 };
  },

  placeLine(line, ctx, params) {
    const previous = ctx.state.continueX;
    if (ctx.lineIndex !== 0 || previous == null) return;
    line.meta.continueX = line.span.x0 === previous + params.offset ? line.span.x0 : "wrapped";
  },

  // Where this paragraph ended, after every placeLine has run.
  paragraphEnd(lines, ctx) {
    const extent = inkExtent(lines[lines.length - 1]);
    return { continueX: extent ? extent.right : ctx.state.continueX };
  },
};

function firstWordWidth(items) {
  let width = 0;
  for (const item of items) {
    if (item.isSpace) break;
    width += item.width;
  }
  return width;
}
