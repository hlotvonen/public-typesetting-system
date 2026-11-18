// No line longer than a number of characters. Spaces inside the line count,
// those at its start and end don't; an added hyphen does.
export default {
  id: "max-chars",
  name: "Max characters per line",

  params: {
    maxChars: { type: "number", default: 75, min: 1, max: 1000, step: 1, label: "Max characters" },
  },

  breakPenalty(candidate, ctx, params) {
    let count = Array.from(ctx.text.slice(ctx.startChar, candidate.char).trim()).length;
    if (candidate.kind === "hyphen") count += 1;
    return count > params.maxChars ? 10000 : 0;
  },
};
