// Keeps a short word ("a", "I", "of") off the end of a line, so it moves to
// the next line with the word it belongs to, as Polish and Czech typesetting
// require for one-letter words. At the default penalty, 10000, the break is
// forbidden unless nothing else fits, like TeX's tie (~). Lower penalties only
// discourage it: the paragraph composer weighs them against the spacing they
// cost.
export default {
  id: "bind-short-words",
  name: "Bind short words",
  params: {
    maxLetters: { type: "number", default: 1, min: 1, max: 3, step: 1, label: "Words up to (letters)" },
    penalty: { type: "number", default: 10000, min: 0, max: 10000, step: 50, label: "Penalty (10000: never break)" },
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind !== "space") return 0;
    const length = wordBefore(ctx.text, candidate.char).length;
    return length > 0 && length <= params.maxLetters ? params.penalty : 0;
  },
};

// The word before the spaces that end at text[end].
function wordBefore(text, end) {
  let k = end;
  while (k > 0 && /\s/.test(text[k - 1])) k--;
  let start = k;
  while (start > 0 && /\p{L}/u.test(text[start - 1])) start--;
  return text.slice(start, k);
}
