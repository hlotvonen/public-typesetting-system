import { applyLimits, isWordSpace } from "./util.js";

// Sentence end: . ! ? … ‽, optionally followed by closing quotes or brackets.
const SENTENCE_END = /[.!?…‽]["'”’»)\]]*$/;

// The fallback's priority: after word spaces (0), before letter spacing (1).
const FALLBACK = 0.5;

// Justifies by stretching only the spaces after sentence-ending punctuation.
// Other spaces don't stretch. All may shrink to the minimum word spacing.
// The last line isn't justified.
export default {
  id: "stretch-sentence-spaces",
  name: "Stretch sentence spaces",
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

  // Marks the spaces after a sentence end as kind "sentence", stretching
  // without limit. With the fallback, the other word spaces stretch without
  // limit too, but later: a part of lower priority, which only stretches on
  // a line with no sentence end to take it first.
  glue(space, ctx, params) {
    applyLimits(space, { stretch: false });
    if (!isWordSpace(space)) return;
    if (SENTENCE_END.test(ctx.text.slice(Math.max(0, space.char - 4), space.char))) {
      space.kind = "sentence";
      space.stretch = Infinity;
    } else if (params.fallback === "justify") {
      space.more = [...(space.more ?? []), { priority: FALLBACK, shrink: 0, stretch: Infinity }];
    }
  },

  pins(line, ctx) {
    if (ctx.isLastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
