// Text a line would rather not break inside: a name, a number with its
// unit, a phrase. InDesign's No Break forbids the break; this only costs
// it, so the paragraph composer weighs it against the spacing it saves. At
// 10000 the break is forbidden unless nothing else fits.
export default {
  id: "keep-together",
  name: "Keep together",
  ranged: true,
  params: {
    penalty: { type: "number", default: 1000, min: 0, max: 10000, step: 50, label: "Penalty (10000: never break)" },
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind === "end" || candidate.kind === "line-end") return 0;
    const at = candidate.char;
    const ranges = params.ranges ?? [{ start: 0, end: ctx.text.length }];
    return ranges.some((range) => range.start < at && at < range.end) ? params.penalty : 0;
  },
};
