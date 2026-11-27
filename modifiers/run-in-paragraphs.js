import { inkExtent } from "./util.js";

// Run-in paragraphs: each paragraph continues on the line where the previous
// one ended, after a paragraph mark with a space on either side. That shared
// line is indented on both sides, like a first-line indent at each end: the
// previous paragraph's last line starts one indent in, and the next
// paragraph's first line stops one indent short of the right edge.
//
// A paragraph only runs in if the mark and its first word fit; otherwise it
// starts on a new line as usual, and the previous paragraph's last line isn't
// indented. An empty paragraph doesn't run in and breaks the run.
//
// Positions are in each paragraph's own frame, mirrored for right-to-left
// text, where the start is x0 too. A paragraph in the other direction from
// the one before runs in from its own start, one indent in, up to the space
// before the previous one's end: on the row, the previous paragraph is at
// its end, so the mark goes there, at the line's end, still between the
// two.
//
// For the web only: InDesign can't set two paragraphs' lines on one row, so
// there a paragraph would only start on a row of its own (indesign/README.md,
// firstBaseline). The plug-in leaves it out (PtsScript.cpp).
export default {
  id: "run-in-paragraphs",
  name: "Run-in paragraphs",
  params: {
    mark: { type: "text", default: "¶", label: "Mark" },
    indent: { type: "number", default: 12, min: 0, max: 72, step: 0.1, unit: "length", label: "Shared line indent, both sides" },
  },

  // The last line, if the next paragraph will run into it, starts one indent
  // in. A paragraph that ran in on its only line is already the shared line.
  pins(line, ctx, params) {
    if (!ctx.isLastLine || !(line.naturalWidth > 0)) return [];
    if (ctx.lineIndex === 0 && runIn(ctx, params)) return [];
    const x = line.span.x0 + params.indent;
    if (!fits(x + line.naturalWidth, ctx.nextText, line.span.x1, ctx, params)) return [];
    return [{ at: "start", x }];
  },

  // Onto the previous paragraph's last line.
  firstBaseline(baseline, ctx, params) {
    const previous = runIn(ctx, params);
    return previous ? previous.baseline : baseline;
  },

  // After the previous paragraph's end and a space, up to one indent short of
  // the end. In the other direction, from one indent in, instead of the
  // first-line indent, up to a space before the previous paragraph's end.
  lineSpan(span, items, ctx, params) {
    const previous = ctx.lineIndex === 0 ? runIn(ctx, params) : null;
    if (!previous) return span;
    const space = ctx.measure(" ");
    if (turned(previous, ctx)) {
      const end = 2 * ctx.frame.x + ctx.frame.width - previous.end; // mirrored into this paragraph's frame
      return { x0: span.x0 - (ctx.style.indents?.firstLine ?? 0) + params.indent, x1: Math.min(span.x1, end - space) };
    }
    return { x0: Math.max(span.x0, previous.end + space), x1: span.x1 - params.indent };
  },

  // The mark, then a space before the first word; in the other direction, a
  // space and the mark after the line's last word, next to the previous
  // paragraph.
  lineStart(ctx, params) {
    const previous = ctx.lineIndex === 0 ? runIn(ctx, params) : null;
    if (!previous) return undefined;
    const at = turned(previous, ctx) ? "end" : "start";
    return { text: params.mark, space: ctx.measure(" "), at };
  },

  placeLine(line, ctx, params) {
    if (ctx.lineIndex === 0 && runIn(ctx, params)) line.meta.runIn = true;
  },

  // Where this paragraph ended, if its last line can be shared: it's indented
  // for it, or it is itself a run-in line.
  paragraphEnd(lines, ctx, params) {
    const last = lines[lines.length - 1];
    const extent = inkExtent(last);
    const indented = last.pins.some((pin) => pin.at === "start" && Math.abs(pin.x - (last.span.x0 + params.indent)) < 1e-6);
    const shared = extent && (indented || last.meta.runIn);
    return { runIn: shared ? { baseline: last.baseline, end: extent.right, direction: ctx.style.direction } : null };
  },
};

// The previous paragraph's end, if this paragraph runs in after it.
function runIn(ctx, params) {
  const previous = ctx.state.runIn;
  if (!previous) return null;
  return fits(previous.end, ctx.text, ctx.frame.x + ctx.frame.width, ctx, params) ? previous : null;
}

// Whether a paragraph with this text fits after end on the shared line: a
// space, the mark, a space and its first word, within one indent of right.
// Whether this paragraph runs in the other direction from the one it runs
// into. A state without a direction (saved before there was one) is left to
// right.
function turned(previous, ctx) {
  return (previous.direction ?? "ltr") !== (ctx.style?.direction ?? "ltr");
}

// The room is the same when the next paragraph is in the other direction.
function fits(end, text, right, ctx, params) {
  if (!text || text.trim() === "") return false;
  const firstWord = text.trimStart().split(/\s/)[0];
  const space = ctx.measure(" ");
  return end + 2 * space + ctx.measure(params.mark) + ctx.measure(firstWord) <= right - params.indent;
}
