import { RUN_LEADING, leadingFor, restyle } from "./util.js";

// Text matching a regular expression at another size, as an InDesign GREP
// style would set it. A pattern that isn't a valid expression changes nothing.
export default {
  id: "pattern-size",
  name: "Pattern size",
  params: {
    pattern: { type: "text", default: "\\p{Lu}\\p{L}+", label: "Pattern (regular expression)" },
    size: { type: "number", default: 18, min: 1, max: 200, step: 0.5, label: "Size (pt)" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    let pattern;
    try {
      pattern = new RegExp(params.pattern, "gu");
    } catch {
      return runs;
    }
    for (const match of ctx.text.matchAll(pattern)) {
      if (match[0].length === 0) continue;
      runs = restyle(runs, match.index, match.index + match[0].length, { fontSize: params.size, ...leadingFor(params) });
    }
    return runs;
  },
};
