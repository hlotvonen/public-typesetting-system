// Keeps a paragraph's last line from being a runt: a single word, or a word's
// end after a hyphen, alone on it. A break after which the rest of the
// paragraph would have fewer than At least (words) words, or fewer than At
// least (characters) characters, gets the penalty. The line before then ends
// a word sooner and brings it down; the paragraph composer may rebreak earlier
// lines instead. At the default penalty, 10000, the break is forbidden unless
// nothing else fits; lower ones only discourage it.
//
// Only the paragraph's last line: a break with a forced line break after it
// leaves the rest to that one. A forced break itself, and one inside a word
// when nothing else fits, are never penalized.
export default {
  id: "avoid-runts",
  name: "Avoid runts",

  params: {
    minWords: { type: "number", default: 2, min: 1, max: 6, step: 1, label: "At least (words)" },
    minChars: { type: "number", default: 0, min: 0, max: 100, step: 1, label: "At least (characters)" },
    penalty: { type: "number", default: 10000, min: 0, max: 10000, step: 50, label: "Penalty (10000: never break)" },
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind === "end" || candidate.kind === "line-end" || candidate.kind === "inside") return 0;
    const rest = ctx.text.slice(candidate.char).trim();
    if (rest === "" || /[\n\r\v\u2028]/.test(rest)) return 0;
    const words = rest.split(/\s+/).length;
    const chars = Array.from(rest).length;
    return words < params.minWords || chars < params.minChars ? params.penalty : 0;
  },
};
