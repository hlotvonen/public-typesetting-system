import { restyle } from "./util.js";
import exempt from "./exempt-from-justification.js";

// Text set at a width of its own, as a date or a logo is, or a span lined
// up with another: scaled to it, or tracked out (or in) to it between its
// letters, none after the last. It's kept on one line (No Break), and
// justification doesn't stretch or shrink it. Its word spaces count at
// their plain width, as at 100% desired word spacing.
export default {
  id: "fit-to-width",
  name: "Fit to width",
  ranged: true,
  params: {
    width: { type: "number", default: 72, min: 1, max: 1000, step: 0.1, unit: "length", label: "Width" },
    by: {
      type: "select", default: "scale", label: "By",
      options: [{ value: "scale", label: "Horizontal scale" }, { value: "tracking", label: "Tracking" }],
    },
  },

  styleRuns(runs, ctx, params) {
    if (!ctx.shape || !(params.width > 0)) return runs;
    for (const range of params.ranges ?? [{ start: 0, end: ctx.text.length }]) {
      // Its pieces, a run's each, and their glyphs as set without scaling
      // or tracking.
      const pieces = runs.filter((run) => run.end > range.start && run.start < range.end).map((run) => {
        const [start, end] = [Math.max(run.start, range.start), Math.min(run.end, range.end)];
        const glyphs = ctx.shape(ctx.text.slice(start, end), { ...run, tracking: 0, horizontalScale: 1 });
        return { run, start, end, glyphs, width: glyphs.reduce((sum, glyph) => sum + glyph.width, 0) };
      });
      const natural = pieces.reduce((sum, piece) => sum + piece.width, 0);
      if (!(natural > 0)) continue;
      runs = restyle(runs, range.start, range.end, { noBreak: true });
      if (params.by === "scale") {
        runs = restyle(runs, range.start, range.end, { horizontalScale: params.width / natural, tracking: 0 });
        continue;
      }
      // The difference shared between each two letters: the characters
      // that start a glyph, but the last.
      const letters = new Set(pieces.flatMap((piece) => piece.glyphs.map((glyph) => piece.start + glyph.char)));
      const gaps = letters.size - 1;
      if (gaps < 1) continue;
      const each = (params.width - natural) / gaps;
      const last = Math.max(...letters);
      for (const { run, start, end } of pieces) {
        runs = restyle(runs, start, end, { horizontalScale: 1, tracking: (each / run.fontSize) * 1000 });
      }
      runs = restyle(runs, last, range.end, { tracking: 0 });
    }
    return runs;
  },

  glue(space, ctx, params) {
    exempt.glue(space, ctx, { spaces: true, letters: true, ranges: params.ranges });
  },
};
