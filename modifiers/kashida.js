// Arabic lengthens joins with kashida before its word spaces stretch, each
// join by at most Max ems of its letter's size. It sets what the paragraph's
// justification settings would (InDesign's Naskh methods, only in its Middle
// East editions), in its place, so it works with whatever stretches the
// lines: Justify, Soft justify, Semi justify and the others. On its own, or
// with a ragged modifier, nothing stretches a line, so it does nothing.
//
// It sets each kashida's limit, which those modifiers' glue copies (by
// applyLimits), and its stretch, for when it's after them in the stack. So
// its place doesn't matter, but for one thing: after a modifier that leaves
// the last line unstretched (Soft justify, without Last line too), its
// kashidas stretch there all the same, if another modifier's pins (Space
// axis's) pull that line wider. Before it, they don't.
//
// Ligatures: where a word's best join is inside a ligature the font makes
// (في in many fonts, Amiri's stacked letters), Keep leaves the ligature and
// lengthens the word's next best join, if it has one. Break sets the word
// as if a tatweel were typed there (فـي), on every line, so its width
// doesn't change from line to line; the tatweel grows from nothing.
// Lam-alef is never broken.
//
// Lengthen: Every word, by the rules above, up to Max. Each line's last
// word puts all of a line's stretch in its last word that takes kashida, as
// far as the line needs, and none in its word spaces: the lines are those
// Every word makes, costed by its stretch (each word's Max, then the word
// spaces'), the stretch put elsewhere (gather, solver.js). Last line's last
// word does that only on the paragraph's last line, which it fills to the
// full measure, if it has such a word; other lines are as with Every word.
// There, as the last line's cost doesn't count, its kashidas may stretch
// without limit: not Infinity, as that's costed against the line's word
// spaces and a line of one word would cost nothing, but more than any line
// needs, by which the pins know there's a word to lengthen.
const UNLIMITED = 1e6;

export default {
  id: "kashida",
  name: "Kashida (Arabic)",
  params: {
    max: { type: "number", default: 1, min: 0, max: 5, step: 0.25, label: "Max (em)" },
    ligatures: {
      type: "select", default: "keep",
      options: [
        { value: "keep", label: "Keep" },
        { value: "break", label: "Break" },
      ],
      label: "Ligatures",
    },
    lengthen: {
      type: "select", default: "every",
      options: [
        { value: "every", label: "Every word" },
        { value: "line", label: "Each line's last word" },
        { value: "last", label: "Last line's last word" },
      ],
      label: "Lengthen",
    },
  },

  glue(space, ctx, params) {
    if (space.kind !== "kashida" || !(space.em > 0)) return;
    const breaks = params?.ligatures === "break";
    // Inside a ligature only when breaking it; its word's other join only
    // when not.
    if (breaks ? space.fallback : space.ligature) {
      space.limits = { shrink: 0, stretch: 0 };
      space.stretch = 0;
      return;
    }
    if (space.ligature) space.unligate = true;
    const lengthen = params?.lengthen;
    // Read isLastLine only when it matters: reading it glues the paragraph
    // twice.
    if (lengthen === "last" && ctx.isLastLine) {
      space.limits = { shrink: 0, stretch: UNLIMITED };
      space.stretch = UNLIMITED;
      space.gather = true;
      return;
    }
    if (lengthen === "line") space.gather = true;
    const stretch = Math.max(params?.max ?? 1, 0) * space.em;
    space.limits = { shrink: 0, stretch };
    space.stretch = stretch;
  },

  // The last line filled, when its last word lengthens: Justify leaves it.
  pins(line, ctx, params) {
    if (params?.lengthen !== "last" || !ctx.isLastLine || !(line.stretch >= UNLIMITED)) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};
