import { RUN_LEADING, leadingFor, restyle } from "./util.js";

// Cascading sizes: the paragraph's first word largest, each word after it
// smaller by a factor, until they reach the paragraph's own size.
export default {
  id: "cascading-word-sizes",
  name: "Cascading word sizes",
  params: {
    largest: { type: "number", default: 36, min: 1, max: 200, step: 0.1, unit: "size", label: "First word" },
    factor: { type: "number", default: 80, min: 10, max: 99, step: 1, label: "Each next word (%)" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    let size = params.largest;
    for (const match of ctx.text.matchAll(/\S+/gu)) {
      if (size <= ctx.style.fontSize) break;
      runs = restyle(runs, match.index, match.index + match[0].length, { fontSize: size, ...leadingFor(params) });
      size *= params.factor / 100;
    }
    return runs;
  },
};
