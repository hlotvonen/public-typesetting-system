// Keeps a paragraph's last line from being a runt: a single word, or a word's
// end after a hyphen or a break between Korean syllables, alone on it. A
// break after which the rest of the
// paragraph would have fewer than At least (words) words, or fewer than At
// least (characters) characters, gets the penalty. The line before then ends
// a word sooner and brings it down; the paragraph composer may rebreak earlier
// lines instead. At the default penalty, 10000, the break is forbidden unless
// nothing else fits; lower ones only discourage it.
//
// Or the runt goes up: Squeeze word spaces and Squeeze letters let the
// paragraph's last line set tighter than the Justification settings'
// minimums, by that many percent of a space (their unit), so a short last
// word fits on the line before. As a line squeezed costs as one shrunk within
// the settings, it's preferred over bringing words down when it fits; and
// any last line may use it, so a paragraph may end a line sooner with no runt
// in sight. Only the last line: the others keep the settings.
//
// Only the paragraph's last line: a break with a forced line break after it
// leaves the rest to that one. A forced break itself is never penalized. A
// break inside a word that is too long for a line, as the last word, is
// forbidden with every other, so it's taken all the same.
import { isWordSpace } from "./util.js";

export default {
  id: "avoid-runts",
  name: "Avoid runts",

  params: {
    minWords: { type: "number", default: 2, min: 1, max: 6, step: 1, label: "At least (words)" },
    minChars: { type: "number", default: 0, min: 0, max: 100, step: 1, label: "At least (characters)" },
    penalty: { type: "number", default: 10000, min: 0, max: 10000, step: 10, label: "Penalty (10000: never break)" },
    squeezeWords: { type: "number", default: 0, min: 0, max: 50, step: 1, label: "Squeeze word spaces (%)" },
    squeezeLetters: { type: "number", default: 0, min: 0, max: 20, step: 1, label: "Squeeze letters (%)" },
  },

  // Set on the limits too, so a modifier after this one that applies them
  // (Justify) keeps the squeeze.
  glue(space, ctx, params) {
    if (!ctx.isLastLine) return;
    const extra = squeeze(space, ctx.style, params);
    if (!(extra > 0)) return;
    space.shrink += extra;
    if (space.limits) space.limits = { ...space.limits, shrink: space.limits.shrink + extra };
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind === "end" || candidate.kind === "line-end") return 0;
    if (enough(ctx.text, candidate.char, params)) return 0;
    const rest = ctx.text.slice(candidate.char).trim();
    if (rest === "" || /[\n\r\v\u2028]/.test(rest)) return 0;
    const words = rest.split(/\s+/).length;
    const chars = Array.from(rest).length;
    return words < params.minWords || chars < params.minChars ? params.penalty : 0;
  },
};

// Whether the text after from has At least's words and characters, read only
// as far as it takes: such a rest is no runt, whatever comes after (a forced
// break too), so a break far from the end costs a few words' reading, not
// the paragraph's. Counted as the trimmed rest is: its runs of non-spaces,
// and its code points from the first to the last of them.
const WORD = /\S+/g;
function enough(text, from, { minWords, minChars }) {
  let words = 0;
  let chars = 0;
  let end = -1;
  WORD.lastIndex = from;
  for (let match; (match = WORD.exec(text)); ) {
    // The spaces before it (one code unit each), then the word's code points.
    if (end >= 0) chars += match.index - end;
    for (const _ of match[0]) chars++;
    end = match.index + match[0].length;
    words++;
    if (words >= minWords && chars >= minChars) return true;
  }
  return false;
}

// How much further a space may shrink on the last line, in points: a word
// space no narrower than nothing, letter spacing below zero if it must.
function squeeze(space, style, { squeezeWords, squeezeLetters }) {
  if (isWordSpace(space) && squeezeWords > 0 && style.wordSpacing.desired > 0) {
    const width = space.natural / style.wordSpacing.desired;
    return Math.min(width * squeezeWords / 100, space.natural - (space.limits?.shrink ?? 0));
  }
  if (space.kind === "letter" && squeezeLetters > 0) return space.unit * squeezeLetters / 100;
  return 0;
}
