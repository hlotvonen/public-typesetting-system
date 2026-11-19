// Where Korean lines may break inside a word, between its syllables. Without
// it, a word breaks there when it's too long for a line of its own, or when
// every line ending at a space would stretch its spaces past the Tolerance.
//
// Breaks: Words and syllables allows those breaks, as long as the word has
// At least before (syllables) before the break and At least after
// (syllables) after it: with 2 after, a particle like 는 isn't left alone at
// the start of the next line; with 2 before, a word's first syllable isn't
// left alone at the end of a line. Punctuation doesn't count. Words only
// (keep-all, as CSS's word-break: keep-all) forbids them,
// so lines break at spaces, and the spaces stretch as far as they must; a
// word too long for a line of its own still breaks, as nothing else fits.
//
// Only breaks between Hangul syllables: other text, and breaks at spaces,
// are left as they are.
const HANGUL = /\p{Script=Hangul}/u;
// The characters that start a syllable: a whole one, a leading consonant
// (decomposed text) or a compatibility jamo.
const SYLLABLE = /[가-힣ᄀ-ᅟꥠ-꥿ㄱ-ㆎ]/;
const FORBIDDEN = 10000;

export default {
  id: "korean-breaks",
  name: "Line breaks (Korean)",

  params: {
    breaks: {
      type: "select", default: "syllables",
      options: [
        { value: "syllables", label: "Words and syllables" },
        { value: "words", label: "Words only (keep-all)" },
      ],
      label: "Breaks",
    },
    minBefore: { type: "number", default: 2, min: 1, max: 6, step: 1, label: "At least before (syllables)" },
    minAfter: { type: "number", default: 2, min: 1, max: 6, step: 1, label: "At least after (syllables)" },
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind !== "inside" || !HANGUL.test(ctx.text[candidate.char] ?? "")) return 0;
    if (params.breaks === "words") return FORBIDDEN;
    const before = syllablesBetween(ctx.text, candidate.char, -1);
    const after = syllablesBetween(ctx.text, candidate.char, 1);
    return before < params.minBefore || after < params.minAfter ? FORBIDDEN : 0;
  },
};

// The syllables in the word from text[at] to its end (step 1), or before
// text[at] to its start (step -1).
function syllablesBetween(text, at, step) {
  let count = 0;
  for (let k = step > 0 ? at : at - 1; k >= 0 && k < text.length && !/\s/.test(text[k]); k += step) {
    if (SYLLABLE.test(text[k])) count++;
  }
  return count;
}
