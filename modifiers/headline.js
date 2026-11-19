// Devanagari's headline (shirorekha), which joins a word's letters,
// stretched to fill a line, as kashida lengthens Arabic's joins: each gap
// between two syllables of a word that the headline runs on through (not
// after ध, whose headline is open on the left, nor where the font or size
// changes) widens by at most Max ems of its letter's size, the headline
// drawn across it. Bengali's and Gurmukhi's headlines too. A conjunct (स्व)
// is one syllable, so never parted.
//
// Like Kashida, it sets each gap's limit, which a justifying modifier's
// glue copies (Justify, Soft justify, Semi justify and the others), and its
// stretch, for when it's after them in the stack. On its own, or with a
// ragged modifier, nothing stretches a line, so it does nothing.
//
// Stretches: Before word spaces, as kashida does, so a line's words widen
// first, up to Max, and its word spaces only past that; or After word
// spaces, so the headline takes only what word spaces at their maximum
// leave.
const AFTER_WORD_SPACES = 0.5;

export default {
  id: "headline",
  name: "Headline (Devanagari)",
  params: {
    max: { type: "number", default: 0.25, min: 0, max: 2, step: 0.05, label: "Max per join (em)" },
    order: {
      type: "select", default: "before",
      options: [
        { value: "before", label: "Before word spaces" },
        { value: "after", label: "After word spaces" },
      ],
      label: "Stretches",
    },
  },

  glue(space, ctx, params) {
    if (space.kind !== "headline" || !(space.em > 0)) return;
    const stretch = Math.max(params?.max ?? 0.25, 0) * space.em;
    space.limits = { shrink: 0, stretch };
    space.stretch = stretch;
    if (params?.order === "after") space.priority = AFTER_WORD_SPACES;
  },
};
