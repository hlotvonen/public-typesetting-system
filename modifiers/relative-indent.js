import { inkExtent } from "./util.js";

// Starts each paragraph's first line at the x where the previous paragraph's
// last line ended, by narrowing that line's span. If not even the first word
// fits there, the span is left as it is.
//
// The x is kept as on the page: a right-to-left paragraph is composed in a
// mirrored frame, so a paragraph after one in the other direction starts
// below where that one ended, and runs on in its own direction.
export default {
  id: "relative-indent",
  name: "Relative indent",
  params: {
    offset: {
      type: "number", default: 0, min: 0, max: 72, step: 0.1,
      unit: "length", label: "Offset from previous end",
    },
  },

  lineSpan(span, items, ctx, params) {
    if (ctx.lineIndex !== 0 || ctx.state.relativeIndentX == null) return span;
    const previous = onPage(ctx, ctx.state.relativeIndentX);
    const x0 = Math.max(span.x0, previous + params.offset);
    if (firstWordWidth(items) > span.x1 - x0 + 1e-6) return span;
    return { x0, x1: span.x1 };
  },

  placeLine(line, ctx, params) {
    if (ctx.lineIndex !== 0 || ctx.state.relativeIndentX == null) return;
    const previous = onPage(ctx, ctx.state.relativeIndentX);
    line.meta.relativeIndentX = line.span.x0 === previous + params.offset ? line.span.x0 : "wrapped";
  },

  // Where this paragraph ended, after every placeLine has run.
  paragraphEnd(lines, ctx) {
    const extent = inkExtent(lines[lines.length - 1]);
    return { relativeIndentX: extent ? onPage(ctx, extent.right) : ctx.state.relativeIndentX };
  },
};

// An x in this paragraph's frame as on the page, or back: the same mirror.
function onPage(ctx, x) {
  return ctx.style.direction === "rtl" ? 2 * ctx.frame.x + ctx.frame.width - x : x;
}

function firstWordWidth(items) {
  let width = 0;
  for (const item of items) {
    if (item.isSpace) break;
    width += item.width;
  }
  return width;
}
