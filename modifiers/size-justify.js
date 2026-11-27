import { RUN_LEADING, leadingFor, restyle } from "./util.js";

const HARD_BREAK = /[\n\r\u2028\u2029]/;

// Breaks the paragraph as flush left would at its own size, then sets each
// line at the size that makes it as wide as its line: the frame less the
// paragraph's indents.
export default {
  id: "size-justify",
  name: "Size justify",

  params: {
    maxSize: { type: "number", default: 200, min: 1, max: 5000, step: 0.1, unit: "size", label: "Largest size" },
    lastLine: { type: "boolean", default: true, label: "Last line too" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    const { text, measure } = ctx;
    const { left, right, firstLine } = ctx.style.indents;
    // Line n's width: the first line has its own indent.
    const widthOf = (n) => ctx.frame.width - left - right - (n === 0 ? firstLine : 0);
    const size = ctx.style.fontSize;
    const words = [...text.matchAll(/\S+/g)].map((m) => ({ start: m.index, end: m.index + m[0].length }));
    if (!words.length || !(widthOf(0) > 0) || !(widthOf(1) > 0)) return runs;

    // Flush-left breaks at the paragraph's size: as many words as fit.
    const lines = [];
    let first = 0;
    for (let i = 1; i <= words.length; i++) {
      const start = words[first].start;
      const hardBreak = i < words.length && HARD_BREAK.test(text.slice(words[i - 1].end, words[i].start));
      if (i === words.length || hardBreak || measure(text.slice(start, words[i].end)) > widthOf(lines.length)) {
        lines.push({ start, end: words[i - 1].end });
        first = i;
      }
    }

    // Each line's size: the paragraph's, scaled by how far short of the frame
    // the line falls (or how far over, for a word wider than it). Rounded
    // down, so the line still fits once it's set at that size.
    let out = runs;
    lines.forEach((line, n) => {
      const last = n === lines.length - 1;
      if (last && !params.lastLine) return;
      const natural = measure(text.slice(line.start, line.end));
      if (!(natural > 0)) return;
      const fontSize = Math.min(params.maxSize, Math.floor(((size * widthOf(n)) / natural) * 100) / 100);
      const end = last ? text.length : lines[n + 1].start;
      out = restyle(out, line.start, end, { fontSize, ...leadingFor(params) });
    });
    return out;
  },
};
