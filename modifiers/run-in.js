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
export default {
  id: "run-in",
  name: "Run-in paragraphs",
  params: {
    mark: { type: "text", default: "¶", label: "Mark" },
    indent: { type: "number", default: 12, min: 0, max: 72, step: 1, label: "Shared line indent, both sides (pt)" },
  },

  // The last line, if the next paragraph will run into it, starts one indent
  // in. A paragraph that ran in on its only line is already the shared line.
  pins(line, ctx, params) {
    if (!ctx.isLastLine || line.items.length === 0) return [];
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
  // the right edge.
  lineSpan(span, items, ctx, params) {
    const previous = ctx.lineIndex === 0 ? runIn(ctx, params) : null;
    if (!previous) return span;
    return { x0: Math.max(span.x0, previous.end + ctx.measure(" ")), x1: span.x1 - params.indent };
  },

  // The mark, then a space before the first word.
  lineStart(ctx, params) {
    if (ctx.lineIndex !== 0 || !runIn(ctx, params)) return undefined;
    return { text: params.mark, space: ctx.measure(" ") };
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
    return { runIn: shared ? { baseline: last.baseline, end: extent.right } : null };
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
function fits(end, text, right, ctx, params) {
  if (!text || text.trim() === "") return false;
  const firstWord = text.trimStart().split(/\s/)[0];
  const space = ctx.measure(" ");
  return end + 2 * space + ctx.measure(params.mark) + ctx.measure(firstWord) <= right - params.indent;
}
