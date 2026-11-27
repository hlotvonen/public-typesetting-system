// TeX's \hangindent and \hangafter: some of the paragraph's lines indented.
// Indent, in points, comes off the start of each indented line, or, negative,
// off its end. After: positive, the lines after that many are indented (1,
// the default: all but the first, as in a bibliography); negative, the first
// that many are (-2: the first two, beside a drop cap).
export default {
  id: "hanging-indent",
  name: "Hanging indent",
  params: {
    indent: { type: "number", default: 18, min: -144, max: 144, step: 0.1, unit: "length", label: "Indent (negative: from the end)" },
    after: { type: "number", default: 1, min: -20, max: 20, step: 1, label: "After lines (negative: the first lines)" },
  },

  lineSpan(span, items, ctx, params) {
    const after = Math.trunc(params.after);
    const indented = after >= 0 ? ctx.lineIndex >= after : ctx.lineIndex < -after;
    if (!indented || !params.indent) return span;
    if (params.indent > 0) return { x0: Math.min(span.x0 + params.indent, span.x1), x1: span.x1 };
    return { x0: span.x0, x1: Math.max(span.x1 + params.indent, span.x0) };
  },
};
