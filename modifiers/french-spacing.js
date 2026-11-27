import { spaceRuns, spotHooks } from "./util.js";

// French punctuation spacing, as the Imprimerie nationale sets it: a thin
// space before ; ! ? and a word space before : and inside « », neither of
// which stretches or shrinks when a line is justified, nor breaks.
//
// It sets the spaces typed there (Vraiment ? « Oui »). With Add missing
// spaces, it also puts them where none is typed (Vraiment? «Oui»), in a gap
// it asks the engine for, without changing the text; not inside 10:30 or
// http://, nor between ? and !. A no-break space typed there is left as the
// font draws it.
//
// The widths are in word spaces, at the paragraph's desired word spacing.
// The Unicode line breaker already keeps the punctuation off a line's start;
// without it, so does this modifier. The plug-in doesn't ask for gaps yet,
// so there it sets only typed spaces.
export default {
  id: "french-spacing",
  name: "French punctuation spacing",
  params: {
    thin: {
      type: "number", default: 0.5, min: 0, max: 1, step: 0.01,
      label: "Before ; ! ? (× word space)",
    },
    wide: {
      type: "number", default: 1, min: 0, max: 1, step: 0.01,
      label: "Before : and inside « » (× word space)",
    },
    guillemets: { type: "boolean", default: true, label: "Inside « »" },
    missing: { type: "boolean", default: true, label: "Add missing spaces" },
  },

  ...spotHooks(spotsOf),
};

const THIN = ";!?";
const MARKS = ";!?:";

function spotsOf(text, params) {
  const spots = [];
  const add = (start, end, width) => spots.push({ start, end, width, bind: true });
  for (const [start, end] of spaceRuns(text)) {
    const [before, after] = [text[start - 1], text[end]];
    if (THIN.includes(after)) add(start, end, params.thin);
    else if (after === ":") add(start, end, params.wide);
    else if (params.guillemets && (after === "»" || before === "«")) add(start, end, params.wide);
  }
  if (!params.missing) return spots;
  for (let at = 1; at < text.length; at++) {
    const mark = text[at];
    if (MARKS.includes(mark)) {
      // Ending a word: a letter, digit or closing mark before it; a space,
      // the end or punctuation after it.
      if (!/[\p{L}\p{N}\p{Pe}\p{Pf}]/u.test(text[at - 1])) continue;
      if (!/^(?:$|[\s;!?:»)\].,…"'’”])/u.test(text.slice(at + 1, at + 2))) continue;
      add(at, at, THIN.includes(mark) ? params.thin : params.wide);
    } else if (params.guillemets && /\S/u.test(text[at - 1])) {
      if (mark === "»" || (text[at - 1] === "«" && /\S/u.test(mark))) add(at, at, params.wide);
    }
  }
  return spots;
}
