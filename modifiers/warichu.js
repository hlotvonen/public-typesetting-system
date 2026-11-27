import { restyle } from "./util.js";

// Warichu: the text set in lines of its own, smaller, stacked inside the
// line (or in one, in the middle of the text's em), as Japanese sets an
// aside, in any script (the engine's warichu run attribute, engine.js's
// WARICHU). The line breaker sees each of its
// characters as wide as its share of its lines, so a line may break inside
// it, where its text may; each line's part is balanced on its own. Opening
// brackets at its start and closing ones at its end may be as tall as its
// lines together, outside them, with room inside them at its start and end
// if asked. Its word spaces are as the stack's glue makes them, as
// Sperrsatz widens them.
export default {
  id: "warichu",
  name: "Warichu",
  ranged: true,
  params: {
    lines: { type: "number", default: 2, min: 1, max: 4, step: 1, label: "Lines" },
    size: { type: "number", default: 50, min: 10, max: 100, step: 5, label: "Size (% of the text's)" },
    gap: { type: "number", default: 0, min: -12, max: 24, step: 0.25, unit: "length", label: "Line spacing" },
    align: {
      type: "select", default: "justify", label: "Alignment",
      options: [
        { value: "justify", label: "Justify, last line start" }, { value: "full", label: "Justify all lines" },
        { value: "start", label: "Start" }, { value: "center", label: "Center" }, { value: "end", label: "End" },
      ],
    },
    minBefore: { type: "number", default: 2, min: 1, max: 20, step: 1, label: "Fewest characters before a break" },
    minAfter: { type: "number", default: 2, min: 1, max: 20, step: 1, label: "Fewest characters after a break" },
    paddingStart: { type: "number", default: 0, min: 0, max: 24, step: 0.25, unit: "length", label: "Space at its start (inside the bracket)" },
    paddingEnd: { type: "number", default: 0, min: 0, max: 24, step: 0.25, unit: "length", label: "Space at its end (inside the bracket)" },
    brackets: { type: "boolean", default: true, label: "Brackets as tall as its lines" },
  },

  styleRuns(runs, ctx, params) {
    const warichu = {
      lines: params.lines, size: params.size / 100, gap: params.gap, align: params.align,
      minBefore: params.minBefore, minAfter: params.minAfter, brackets: params.brackets,
      paddingStart: params.paddingStart, paddingEnd: params.paddingEnd,
    };
    for (const range of params.ranges ?? [{ start: 0, end: ctx.text.length }]) {
      runs = restyle(runs, range.start, range.end, { warichu });
    }
    return runs;
  },
};
