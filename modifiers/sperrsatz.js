import { addFeatures, inRanges, isWordSpace, restyle } from "./util.js";

// Sperrsatz: emphasis by letterspacing, as German has it. Unlike tracking,
// nothing is added after a word's last letter, the word spaces around and
// between its words widen by as much, and its ligatures (fi, fl) are taken
// apart; those its script can't do without stay. With Track word spaces
// too, a word space widens as tracking would widen it: by the spacing after
// the letter before it and after itself, twice the spacing.
export default {
  id: "sperrsatz",
  name: "Sperrsatz",
  ranged: true,
  params: {
    spacing: { type: "number", default: 150, min: 0, max: 1000, step: 1, label: "Spacing (1/1000 em)" },
    ligatures: { type: "boolean", default: false, label: "Keep ligatures" },
    spaces: { type: "boolean", default: false, label: "Track word spaces too" },
  },

  styleRuns(runs, ctx, params) {
    for (const [start, end] of words(ctx.text, params.ranges)) {
      // Between its letters: tracking after each but the last.
      for (const run of runs.filter((each) => each.end > start && each.start < end - 1)) {
        const [from, to] = [Math.max(run.start, start), Math.min(run.end, end - 1)];
        runs = restyle(runs, from, to, { tracking: (run.tracking ?? 0) + params.spacing });
      }
      if (!params.ligatures) runs = addFeatures(runs, start, end, ["-liga", "-dlig"]);
    }
    return runs;
  },

  // A word space beside a spaced word: wider by the spacing, or twice it.
  glue(space, ctx, params) {
    if (!isWordSpace(space) || space.char < 0) return;
    let after = space.char;
    while (after < ctx.text.length && /\s/u.test(ctx.text[after])) after++;
    const spaced = (char) => char >= 0 && char < ctx.text.length && /\S/u.test(ctx.text[char]) && inRanges(params.ranges, char);
    if (!spaced(space.char - 1) && !spaced(after)) return;
    space.natural += (params.spaces ? 2 : 1) * (params.spacing / 1000) * (space.em ?? ctx.style.fontSize);
  },
};

// The words in ranges, each [start, end): runs of characters that aren't
// spaces, cut at the ranges' ends.
function words(text, ranges) {
  const out = [];
  for (const range of ranges ?? [{ start: 0, end: text.length }]) {
    for (const match of text.slice(range.start, range.end).matchAll(/\S+/gu)) {
      out.push([range.start + match.index, range.start + match.index + match[0].length]);
    }
  }
  return out;
}
