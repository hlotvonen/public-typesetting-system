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
    const offset = params.count === "story" && ctx.state.alternateRagOdd ? 1 : 0;
    const odd = (offset + ctx.lineIndex) % 2 === 0; // lineIndex 0 is line 1
    return odd ? 0 : 1;
  },

  // For the engine's fast path (fast.js): align doesn't change a line's cost,
  // so lines from other line numbers may share it; the line's own number
  // places it when it's built.
  fast() {
    return {};
  },

  // Across paragraphs, carries whether an odd number of lines came before:
  // only that, so a paragraph that gains two lines changes nothing after it,
  // and InDesign needn't set the paragraphs after it again. Per paragraph,
  // nothing.
  paragraphEnd(lines, ctx, params) {
    if (params.count !== "story") return {};
    return { alternateRagOdd: (ctx.state.alternateRagOdd === true) !== (lines.length % 2 === 1) };
  },
};
