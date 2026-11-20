// TeX's \parshape: each line's width from a list, the last repeating. Widths
// in points or percent of the line's span ("100%, 90%, 80%"), each at most
// the span; the narrower line sits at the span's start, center or end. Shapes
// that need the line count (a circle) can't be made this way: it isn't known
// until the paragraph is composed.
export default {
  id: "paragraph-shape",
  name: "Paragraph shape",
  params: {
    widths: { type: "text", default: "100%, 90%, 80%, 70%", label: "Widths (pt or %, the last repeats)" },
    position: {
      type: "select", default: "start",
      options: [
        { value: "start", label: "Start" },
        { value: "center", label: "Center" },
        { value: "end", label: "End" },
      ],
      label: "Narrower lines at",
    },
  },

  lineSpan(span, items, ctx, params) {
    const widths = widthsOf(params.widths);
    if (widths.length === 0) return span;
    const { value, percent } = widths[Math.min(ctx.lineIndex, widths.length - 1)];
    const room = span.x1 - span.x0;
    const width = Math.min(Math.max(percent ? (room * value) / 100 : value, 0), room);
    const offset = (room - width) * (params.position === "end" ? 1 : params.position === "center" ? 0.5 : 0);
    return { x0: span.x0 + offset, x1: span.x0 + offset + width };
  },
};

// "100%, 90%, 200" → [{ value: 100, percent: true }, …]; what isn't a number
// is left out.
const parsed = new Map();
function widthsOf(text) {
  const key = String(text ?? "");
  if (!parsed.has(key)) {
    const widths = [];
    for (const part of key.split(/[,;\s]+/)) {
      const match = /^(-?\d+(?:\.\d+)?)(%?)$/.exec(part.trim());
      if (match) widths.push({ value: Number(match[1]), percent: match[2] === "%" });
    }
    parsed.set(key, widths);
  }
  return parsed.get(key);
}
