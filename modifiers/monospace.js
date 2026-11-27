import { restyle } from "./util.js";

// Monospace: each character (a letter with its marks: a grapheme) in a
// cell of the same width, as a monospaced font sets them, or CSS's
// text-transform: full-width with the full-width forms: a full em, half
// of one, the widest of the text's characters, or a width given. The room
// is tracking after it, so lines break and justify on the cells. Scaled:
// not, a glyph wider than its cell squeezed to it, or every glyph scaled
// to its cell's width, narrower ones widened. Each character is set on
// its own, so nothing is kerned or ligated. In its cell, at its start or
// centered (its glyphShift half the room). The text's own tracking is
// after the cell, as between any letters.
export default {
  id: "monospace",
  name: "Monospace",
  ranged: true,
  params: {
    cell: {
      type: "select", default: "full", label: "Cell",
      options: [
        { value: "full", label: "Full width (1 em)" }, { value: "half", label: "Half width (½ em)" },
        { value: "widest", label: "The widest character's" }, { value: "custom", label: "Width below" },
      ],
    },
    width: { type: "number", default: 60, min: 10, max: 300, step: 1, label: "Width (% of the size)" },
    align: {
      type: "select", default: "center", label: "In its cell",
      options: [{ value: "center", label: "Centered" }, { value: "start", label: "At its start" }],
    },
    scale: {
      type: "select", default: "wider", label: "Scale to the cell",
      options: [
        { value: "none", label: "None" }, { value: "wider", label: "Squeeze wider characters" },
        { value: "all", label: "Every character" },
      ],
    },
  },

  styleRuns(runs, ctx, params) {
    if (!ctx.shape) return runs;
    const measured = measurer(ctx);
    for (const range of params.ranges ?? [{ start: 0, end: ctx.text.length }]) {
      const clusters = graphemes(ctx.text, range).map(([start, end]) => {
        const run = runs.find((each) => each.start <= start && start < each.end);
        return { start, end, run, natural: run ? measured(ctx.text.slice(start, end), run) : 0 };
      }).filter((cluster) => cluster.run);
      const widest = Math.max(0, ...clusters.filter((c) => /\S/u.test(ctx.text.slice(c.start, c.end))).map((c) => c.natural));
      for (const { start, end, run, natural } of clusters) {
        const cell = params.cell === "widest" ? widest
          : run.fontSize * (params.cell === "half" ? 0.5 : params.cell === "custom" ? params.width / 100 : 1);
        if (!(cell > 0) || !(natural > 0)) continue;
        const squeeze = params.scale === "all" || (params.scale === "wider" && natural > cell) ? cell / natural : 1;
        // The room that makes it the cell's width, in thousandths of an em:
        // tracked after it, with the text's own, and half of it before the
        // glyph if centered.
        const room = ((cell - natural * squeeze) / run.fontSize) * 1000;
        runs = restyle(runs, start, end, {
          tracking: (run.tracking ?? 0) + room,
          ...(params.align === "center" ? { glyphShift: (run.glyphShift ?? 0) + room / 2 } : {}),
          ...(squeeze !== 1 ? { horizontalScale: (run.horizontalScale ?? 1) * squeeze } : {}),
        });
      }
    }
    return runs;
  },
};

// The width of some text in a run, without its tracking; each measured once a call.
function measurer(ctx) {
  const widths = new Map();
  return (text, run) => {
    const key = `${text}|${run.fontSize}|${run.horizontalScale ?? 1}`;
    const font = run.font;
    if (!widths.has(font)) widths.set(font, new Map());
    const known = widths.get(font);
    if (!known.has(key)) {
      const glyphs = ctx.shape(text, { ...run, tracking: 0 });
      known.set(key, glyphs.reduce((sum, glyph) => sum + glyph.width, 0));
    }
    return known.get(key);
  };
}

const segmenter = typeof Intl !== "undefined" && Intl.Segmenter ? new Intl.Segmenter(undefined, { granularity: "grapheme" }) : null;

// The graphemes in a range, each [start, end): a letter with its marks.
function graphemes(text, range) {
  const slice = text.slice(range.start, range.end);
  if (!segmenter) return [...slice].reduce((out, char) => {
    const start = out.length ? out[out.length - 1][1] : range.start;
    out.push([start, start + char.length]);
    return out;
  }, []);
  return [...segmenter.segment(slice)].map(({ index, segment }) => [range.start + index, range.start + index + segment.length]);
}
