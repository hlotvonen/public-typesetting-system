import { RUN_LEADING, inRanges, leadingFor, restyle } from "./util.js";

// A size, or a variable font's axis, changing across text, letter by letter
// or word by word: from one value at its start to another at its end,
// evenly, or eased in, out or both. Each range of the text ramps on its own;
// the spaces in it take the value of the letter or word before them.
export default {
  id: "ramp",
  name: "Ramp",
  ranged: true,
  params: {
    property: {
      type: "select", default: "size", label: "Ramp",
      options: [{ value: "size", label: "Size" }, { value: "axis", label: "An axis" }],
    },
    axis: { type: "text", default: "wght", label: "Axis (for Ramp: An axis)" },
    from: { type: "number", default: 8, step: 0.1, label: "From" },
    to: { type: "number", default: 24, step: 0.1, label: "To" },
    each: {
      type: "select", default: "letter", label: "Changing at",
      options: [{ value: "letter", label: "Each letter" }, { value: "word", label: "Each word" }],
    },
    easing: {
      type: "select", default: "linear", label: "Easing",
      options: [{ value: "linear", label: "Even" }, { value: "in", label: "In" }, { value: "out", label: "Out" }, { value: "both", label: "In and out" }],
    },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    const ranges = params.ranges ?? [{ start: 0, end: ctx.text.length }];
    const tag = params.axis.trim();
    if (params.property === "axis" && !/^[\x20-\x7e]{4}$/.test(tag)) return runs;
    for (const range of ranges) {
      // The steps: each letter (each character but spaces) or word, in the range.
      const steps = [];
      const pattern = params.each === "word" ? /\S+/gu : /\S/gu;
      for (const match of ctx.text.slice(range.start, range.end).matchAll(pattern)) {
        steps.push([range.start + match.index, range.start + match.index + match[0].length]);
      }
      steps.forEach(([start, stepEnd], k) => {
        if (!inRanges(params.ranges, start)) return;
        const end = k + 1 < steps.length ? steps[k + 1][0] : stepEnd;
        const t = ease(steps.length > 1 ? k / (steps.length - 1) : 0, params.easing);
        const value = params.from + (params.to - params.from) * t;
        if (params.property === "size") {
          if (value > 0) runs = restyle(runs, start, end, { fontSize: value, ...leadingFor(params) });
          return;
        }
        const given = runs.find((run) => run.start <= start && start < run.end)?.variations ?? {};
        runs = restyle(runs, start, end, { variations: { ...given, [tag]: value } });
      });
    }
    return runs;
  },
};

function ease(t, easing) {
  if (easing === "in") return t * t;
  if (easing === "out") return 1 - (1 - t) * (1 - t);
  if (easing === "both") return t < 0.5 ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
  return t;
}
