// How far a justified line may widen the gaps between words in Thai, and in
// Lao, Khmer and Myanmar, which are also written without spaces between
// words: in ems of the letter after the gap, after the line's word spaces
// have stretched. A line with no word spaces widens them further. Needs where
// words start from the engine's lineBreaks option.
export default {
  id: "thai-word-gaps",
  name: "Word gaps (Thai)",

  params: {
    max: { type: "number", default: 0.25, min: 0, max: 1, step: 0.05, label: "Between words, max (em)" },
  },

  languageSettings(ctx, params) {
    return { wordGap: { max: params.max } };
  },
};
