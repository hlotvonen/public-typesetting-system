// How far a justified line may widen the gaps between words in Thai, and in
// Lao, Khmer and Myanmar, which are also written without spaces between
// words: in ems of the letter after the gap, after the line's word spaces
// have stretched. A line with no word spaces widens them further. Needs where
// words start from the engine's lineBreaks option.
//
// Distributed (Word's Thai Distributed): the gaps between letters inside
// words widen too, each as far as a gap between words, so a line's stretch
// is spread over all of it rather than gathered between its words.
export default {
  id: "thai-word-gaps",
  name: "Word gaps (Thai)",

  params: {
    max: { type: "number", default: 0.25, min: 0, max: 1, step: 0.01, label: "Between words, max (em)" },
    distribute: { type: "boolean", default: false, label: "Distributed (between letters too)" },
  },

  languageSettings(ctx, params) {
    return { wordGap: { max: params.max, distribute: params.distribute } };
  },
};
