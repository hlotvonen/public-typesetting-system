// Text in parentheses set narrower, on a variable font's width axis (wdth),
// as an aside: (like this). Width is the axis value, in the font's own units:
// for a standard wdth axis, percent of the normal width, 100 normal; it's
// kept within the font's range, and a font without the axis (EB Garamond)
// is left as it is. With Brackets too, text in [ ] also.
//
// The parentheses are set narrower with the text, unless Parentheses too is
// off. Parentheses inside parentheses are one aside; one that isn't closed
// in the paragraph is left as it is.
//
// The paragraph's width axis (Justification) doesn't vary the narrowed text:
// it's set at its width, its glyph scaling still applies.
//
// Web only: the plug-in's styleRuns reads only sizes.
import { restyle } from "./util.js";

export default {
  id: "narrow-parentheses",
  name: "Narrow parentheses",
  params: {
    width: { type: "number", default: 80, min: 25, max: 200, step: 1, label: "Width (wdth axis, 100 = normal)" },
    marks: { type: "boolean", default: true, label: "Parentheses too" },
    brackets: { type: "boolean", default: false, label: "Brackets too [ ]" },
  },

  styleRuns(runs, ctx, params) {
    let out = runs;
    for (const [start, end] of asidesOf(ctx.text, params.brackets ? "([" : "(")) {
      const [from, to] = params.marks ? [start, end] : [start + 1, end - 1];
      if (to <= from) continue;
      out = out.flatMap((run) => (run.end <= from || run.start >= to ? [run]
        : restyle([run], from, to, { variations: { ...run.variations, wdth: params.width } })));
    }
    return out;
  },
};

const CLOSE = { "(": ")", "[": "]" };

// Each outermost aside, [start, end) from its opening mark through its
// closing one.
function asidesOf(text, opening) {
  const asides = [];
  const stack = [];
  for (let k = 0; k < text.length; k++) {
    const c = text[k];
    if (opening.includes(c)) {
      stack.push(c);
      if (stack.length === 1) asides.push([k, -1]);
    } else if (stack.length > 0 && c === CLOSE[stack[stack.length - 1]]) {
      stack.pop();
      if (stack.length === 0) asides[asides.length - 1][1] = k + 1;
    }
  }
  return asides.filter(([, end]) => end > 0);
}
