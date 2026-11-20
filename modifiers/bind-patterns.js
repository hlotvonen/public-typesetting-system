// No break between words that belong together: after an abbreviation that
// takes a name (Mr., Dr., St.) or an initial (J. R. R. Tolkien), before a
// unit after a number (10 kg, 5 %), before a lone dash, which would start a
// line. A break between words is bound if the text before it matches Before
// (at its end, spaces left out) or the text after it matches After (at its
// start), regular expressions as JavaScript writes them, with the u flag.
// At the default penalty, 10000, a bound break is taken only if nothing
// else fits, as Bind short words'.
export default {
  id: "bind-patterns",
  name: "Bind patterns",
  params: {
    before: {
      type: "text", default: "(?<!\\p{L})(?:Mr|Mrs|Ms|Dr|St|Prof|Mt|No|pp?|\\p{Lu})\\.$",
      label: "Before the break (regular expression)",
    },
    after: {
      type: "text", default: "^(?:[–—](?!\\S)|(?:%|‰|°[CF]?|€|£|¥|kr|kg|mg|g|km|cm|mm|m|ml|l|min|h|s)(?![\\p{L}\\p{N}]))",
      label: "After the break (regular expression)",
    },
    penalty: { type: "number", default: 10000, min: 0, max: 10000, step: 50, label: "Penalty (10000: never break)" },
  },

  breakPenalty(candidate, ctx, params) {
    if (candidate.kind !== "space") return 0;
    const at = candidate.char;
    const before = patternOf(params.before);
    const after = patternOf(params.after);
    const bound = (before && before.test(ctx.text.slice(Math.max(at - REACH, 0), at).replace(/\s+$/u, "")))
      || (after && after.test(ctx.text.slice(at, at + REACH)));
    return bound ? params.penalty : 0;
  },
};

// How far either side of the break the patterns look.
const REACH = 64;

// The expression, or null if it's empty or not one.
const compiled = new Map();
function patternOf(source) {
  const key = String(source ?? "");
  if (!compiled.has(key)) {
    let pattern = null;
    try {
      if (key) pattern = new RegExp(key, "u");
    } catch {
      pattern = null;
    }
    compiled.set(key, pattern);
  }
  return compiled.get(key);
}
