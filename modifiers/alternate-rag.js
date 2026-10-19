// Odd lines (1st, 3rd, …) flush left, even lines flush right. Only applies
// to lines no pin holds, so justified lines stay justified.
export default {
  id: "alternate-rag",
  name: "Alternate rag",
  params: {
    count: {
      type: "select", default: "paragraph",
      options: [
        { value: "paragraph", label: "Per paragraph" },
        { value: "story", label: "Across paragraphs" },
      ],
      label: "Count lines",
    },
  },

  align(line, ctx, params) {
    const offset = params.count === "story" ? ctx.state.alternateRagLines ?? 0 : 0;
    const odd = (offset + ctx.lineIndex) % 2 === 0; // lineIndex 0 is line 1
    return odd ? 0 : 1;
  },

  // Carries the running line count to the next paragraph.
  paragraphEnd(lines, ctx) {
    return { alternateRagLines: (ctx.state.alternateRagLines ?? 0) + lines.length };
  },
};
