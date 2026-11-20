// French punctuation spacing, as the Imprimerie nationale sets it: a thin
// space before ; ! ? and a word space before : and inside « », neither of
// which stretches or shrinks when a line is justified, nor breaks.
//
// It sets the spaces typed there (Vraiment ? « Oui »). With Add missing
// spaces, it also puts them where none is typed (Vraiment? «Oui»), in the
// gap the engine leaves there (kind "punctuation"), without changing the
// text; not inside 10:30 or http://, nor between ? and !. A no-break space
// typed there is left as the font draws it.
//
// The widths are in word spaces, at the paragraph's desired word spacing.
// The Unicode line breaker already keeps the punctuation off a line's start;
// without it, so does this modifier.
export default {
  id: "french-spacing",
  name: "French punctuation spacing",
  params: {
    thin: {
      type: "number", default: 0.5, min: 0, max: 1, step: 0.05,
      label: "Before ; ! ? (× word space)",
    },
    wide: {
      type: "number", default: 1, min: 0, max: 1, step: 0.05,
      label: "Before : and inside « » (× word space)",
    },
    guillemets: { type: "boolean", default: true, label: "Inside « »" },
    missing: { type: "boolean", default: true, label: "Add missing spaces" },
  },

  glue(space, ctx, params) {
    if (space.kind === "punctuation") {
      if (!params.missing) return;
      const width = missingWidthOf(ctx.text, space.char, params);
      if (width === null) return;
      space.natural = width * (space.unit ?? 0) * (ctx.style?.wordSpacing?.desired ?? 1);
    } else if (space.kind === "space" || space.kind === "sentence") {
      const width = typedWidthOf(ctx.text, space.char, params);
      if (width === null) return;
      space.kind = "fixed";
      space.natural *= width;
    } else {
      return;
    }
    space.shrink = 0;
    space.stretch = 0;
    space.overstretch = false;
    space.limits = { shrink: 0, stretch: 0 };
    delete space.more;
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind !== "space") return 0;
    let start = candidate.char;
    while (start > 0 && /\s/u.test(ctx.text[start - 1])) start--;
    return start < candidate.char && typedWidthOf(ctx.text, start, params) !== null ? 10000 : 0;
  },
};

const THIN = ";!?";
const MARKS = ";!?:";

// How wide the run of spaces at text[at] is, in word spaces, or null if it
// isn't one this modifier sets.
function typedWidthOf(text, at, params) {
  let end = at;
  while (end < text.length && /\s/u.test(text[end])) end++;
  if (end === at || end >= text.length || at === 0) return null;
  const after = text[end];
  const before = text[at - 1];
  if (/\s/u.test(before)) return null;
  if (THIN.includes(after)) return params.thin;
  if (after === ":") return params.wide;
  if (params.guillemets && (after === "»" || before === "«")) return params.wide;
  return null;
}

// How wide the gap before text[at] is, in word spaces, where no space is
// typed: before ; ! ? : that end a word (a space, the end or punctuation
// after them, a letter, digit or closing mark before), before », after «.
function missingWidthOf(text, at, params) {
  const mark = text[at];
  if (MARKS.includes(mark)) {
    if (!/[\p{L}\p{N}\p{Pe}\p{Pf}]/u.test(text[at - 1] ?? "")) return null;
    if (!/^(?:$|[\s;!?:»)\].,…"'’”])/u.test(text.slice(at + 1, at + 2))) return null;
    return THIN.includes(mark) ? params.thin : params.wide;
  }
  if (!params.guillemets) return null;
  if (mark === "»" || text[at - 1] === "«") return params.wide;
  return null;
}
