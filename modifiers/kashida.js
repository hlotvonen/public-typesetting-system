// Arabic lengthens joins with kashida before its word spaces stretch, each
// join by at most Max ems of its letter's size. It sets what the paragraph's
// justification settings would (InDesign's Naskh methods, only in its Middle
// East editions), in its place, so it works with whatever stretches the
// lines: Justify, Soft justify, Semi justify and the others. On its own, or
// with a ragged modifier, nothing stretches a line, so it does nothing.
//
// It sets each kashida's limit, which those modifiers' glue copies (by
// applyLimits), and its stretch, for when it's after them in the stack. So
// its place doesn't matter, but for one thing: after a modifier that leaves
// the last line unstretched (Soft justify, without Last line too), its
// kashidas stretch there all the same, if another modifier's pins (Space
// axis's) pull that line wider. Before it, they don't.
export default {
  id: "kashida",
  name: "Kashida",
  params: {
    max: { type: "number", default: 1, min: 0, max: 5, step: 0.25, label: "Max (em)" },
  },

  glue(space, ctx, params) {
    if (space.kind !== "kashida" || !(space.em > 0)) return;
    const stretch = Math.max(params?.max ?? 1, 0) * space.em;
    space.limits = { shrink: 0, stretch };
    space.stretch = stretch;
  },
};
