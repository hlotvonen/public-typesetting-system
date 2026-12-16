import { inkExtent } from "./util.js";

// Dropline paragraphs: starts each paragraph's first line at the x where the
// previous paragraph's last line ended, plus the offset, by narrowing that
// line's span. A negative offset starts it back under the previous line's
// end. The paragraph starts on a new line instead, at the line's start, if
// not even the first word fits there, or if less than the given share of the
// line's width is left. Either way the first line is indented at least the
// minimum indent, if its first word fits.
//
// The x is kept as on the page: a right-to-left paragraph is composed in a
// mirrored frame, so a paragraph after one in the other direction starts
// below where that one ended, and runs on in its own direction.
export default {
  id: "dropline-indent",
  name: "Dropline indent",
  params: {
    offset: {
      type: "number", default: 0, min: -72, max: 72, step: 0.1,
      unit: "length", label: "Offset from previous end",
    },
    minIndent: {
      type: "number", default: 0, min: 0, max: 144, step: 0.1,
      unit: "length", label: "Minimum indent",
    },
    newLineBelow: {
      type: "number", default: 0, min: 0, max: 100, step: 1,
      label: "New line if less is left than (% of line)",
    },
  },

  lineSpan(span, items, ctx, params) {
    if (ctx.lineIndex !== 0 || ctx.state.droplineIndentX == null) return span;
    const first = firstWordWidth(items);
    const least = Math.min(span.x0 + params.minIndent, span.x1);
    const x0 = Math.max(least, Math.min(target(ctx, params), span.x1));
    const left = span.x1 - x0;
    if (first <= left + 1e-6 && left >= (params.newLineBelow / 100) * (span.x1 - span.x0) - 1e-6) return { x0, x1: span.x1 };
    // A new line: at the minimum indent, if the first word fits there.
    if (least > span.x0 && first <= span.x1 - least + 1e-6) return { x0: least, x1: span.x1 };
    return span;
  },

  placeLine(line, ctx, params) {
    if (ctx.lineIndex !== 0 || ctx.state.droplineIndentX == null) return;
    line.meta.droplineIndentX = line.span.x0 < target(ctx, params) - 1e-6 ? "wrapped" : line.span.x0;
  },

  // Where this paragraph ended, after every placeLine has run.
  paragraphEnd(lines, ctx) {
    const extent = inkExtent(lines[lines.length - 1]);
    return { droplineIndentX: extent ? onPage(ctx, extent.right) : ctx.state.droplineIndentX };
  },
};

// Where the first line would start, in this paragraph's frame.
function target(ctx, params) {
  return onPage(ctx, ctx.state.droplineIndentX) + params.offset;
}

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
