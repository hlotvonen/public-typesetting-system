import { applyLimits, isWordSpace } from "./util.js";

// Sentence end: . ! ? … ‽, optionally followed by closing quotes or brackets.
const SENTENCE_END = /[.!?…‽]["'”’»)\]]*$/;

// Justifies by stretching only the spaces after sentence-ending punctuation.
// Other spaces don't stretch. All may shrink to the minimum word spacing.
// The last line isn't justified.
export default {
  id: "sentence-justify",
  name: "Sentence justify",
  params: {
    fallback: {
      type: "select", default: "ragged",
      options: [
        { value: "ragged", label: "Stay ragged" },
        { value: "justify", label: "Justify all spaces" },
      ],
      label: "Lines without a sentence end",
    },
  },

  // Marks the spaces after a sentence end as kind "sentence".
  glue(line, ctx, params) {
    for (const e of line.expansions.filter(isWordSpace)) {
      const char = line.items[e.after + 1].char;
      if (SENTENCE_END.test(ctx.text.slice(Math.max(0, char - 4), char))) e.kind = "sentence";
    }
    const sentences = line.expansions.filter((e) => e.kind === "sentence");
    const stretchy = sentences.length === 0 && params.fallback === "justify"
      ? line.expansions.filter(isWordSpace)
      : sentences;
    for (const e of line.expansions) applyLimits(e, { stretch: false });
    for (const e of stretchy) e.stretch = Infinity;
  },

  pins(line, ctx) {
    if (ctx.isLastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
