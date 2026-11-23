import softJustify, { IF_IT_FITS } from "./soft-justify.js";

// Rag pattern (Swiss rag, Flattersatz): a ragged edge with a rhythm. The pattern gives how
// far short of the edge each line aims to end, its target, in points,
// repeating down the paragraph from its first line: "0 12", the default,
// makes lines alternate long and short; "0 12 6" a three-line wave.
//
// Each line's tolerance zone is a band: from its target to Soft justify's
// Tolerance zone further in, Soft justify set above it in the stack; alone,
// 6 pt.
// A line ending short of the band is stretched to it, as far as the
// Justification settings allow, as in Soft justify. A line reaching past its
// target, toward the edge, is shrunk to end at it if the settings allow
// that; one that still reaches past it costs a penalty, Strength's: none at
// 0%, rising steeply, to a break forbidden unless nothing else fits at 100%.
// So at 100%, words that don't fit before the target are shrunk in or go to
// the next line. The last line follows no pattern, unless Last line too is
// on: then it's set as the others.
//
// Whether a line can shrink to its target is estimated from the text, as
// breakPenalty sees no line: its words measured, and the shrink the
// Justification settings give its word spaces, letter spacing and glyphs.
export default {
  id: "rag-pattern",
  name: "Rag pattern",

  params: {
    pattern: { type: "text", default: "0 12", label: "Pattern (pt short)" },
    strength: { type: "number", default: 50, min: 0, max: 100, step: 5, label: "Strength (%)" },
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(space, ctx, params) {
    softJustify.glue(space, ctx, { lastLine: params.lastLine });
  },

  rag(line, ctx, params) {
    const band = Number.isFinite(line.ragZone) ? line.ragZone : ALONE;
    return { zone: patternAt(ctx, params) + band, lastLine: Boolean(params.lastLine) };
  },

  // Shrunk to end at the target, if it reaches past it and can; otherwise as
  // Soft justify: stretched toward the band if it ends short of it.
  pins(line, ctx, params) {
    const target = patternAt(ctx, params);
    if ((!ctx.isLastLine || params.lastLine) && params.strength > 0 && target > 0) {
      const { x0, x1 } = line.span;
      const length = x1 - x0 - target;
      if (line.naturalWidth > length + 1e-6 && line.naturalWidth - line.shrink <= length) {
        const start = x0 + Math.min(Math.max(line.align ?? 0, 0), 1) * target;
        return [{ at: "start", x: start, ...IF_IT_FITS }, { at: "end", x: start + length, ...IF_IT_FITS }];
      }
    }
    const zone = Number.isFinite(line.ragZone) ? line.ragZone : target + ALONE;
    return softJustify.pins(line, ctx, { zone, lastLine: params.lastLine });
  },

  // Strength's penalty for a line that reaches past its target even shrunk.
  breakPenalty(candidate, ctx, params) {
    if ((candidate.kind === "end" && !params.lastLine) || params.strength <= 0) return 0;
    const target = patternAt(ctx, params);
    if (target <= 0) return 0;
    const text = ctx.text.slice(ctx.startChar, candidate.char).trim();
    if (!text) return 0;
    const { wordSpacing: words, letterSpacing: letters, glyphScaling: glyphs } = ctx.style;
    const space = ctx.measure(" ");
    const { spaces, glyphCount } = countsOf(text);
    const gaps = Math.max(glyphCount - spaces - 1, 0);
    const ink = ctx.measure(text) - spaces * space;
    const hyphen = candidate.kind === "hyphen" ? ctx.measure("-") : 0;
    const natural = ink + hyphen + spaces * space * words.desired + gaps * space * letters.desired;
    const shrink = spaces * space * Math.max(words.desired - words.min, 0)
      + gaps * space * Math.max(letters.desired - letters.min, 0)
      + ink * Math.max(glyphs.desired - glyphs.min, 0);
    if (natural - shrink <= ctx.span.x1 - ctx.span.x0 - target + 0.01) return 0;
    return params.strength >= 100 ? 10000 : 10000 ** (params.strength / 100) - 1;
  },
};

// A trimmed text's runs of white space, and its UTF-16 units that aren't
// white space, as text.match(/\s+/g) and text.replace(/\s/g, "") count
// them, in one pass: the regexes cost most of breakPenalty's time.
function countsOf(text) {
  let spaces = 0;
  let glyphCount = 0;
  let inSpace = false;
  for (let k = 0; k < text.length; k++) {
    const white = isWhite(text.charCodeAt(k));
    if (white && !inSpace) spaces++;
    if (!white) glyphCount++;
    inSpace = white;
  }
  return { spaces, glyphCount };
}

// What \s matches: WhiteSpace and LineTerminator, all in the BMP.
function isWhite(code) {
  return (code >= 0x09 && code <= 0x0d) || code === 0x20 || code === 0xa0 || code === 0x1680 ||
    (code >= 0x2000 && code <= 0x200a) || code === 0x2028 || code === 0x2029 || code === 0x202f ||
    code === 0x205f || code === 0x3000 || code === 0xfeff;
}

// The band's width with no Soft justify above.
const ALONE = 6;

// The pattern's values, parsed once for each pattern text: every hook asks
// for them on every line tried.
const parsed = new Map();
function patternOf(text) {
  let pattern = parsed.get(text);
  if (!pattern) {
    if (parsed.size >= 64) parsed.clear();
    pattern = text.split(/[\s,;]+/).map(Number).filter(Number.isFinite);
    parsed.set(text, pattern);
  }
  return pattern;
}

// The line's target: its pattern value, by its index in the paragraph.
function patternAt(ctx, params) {
  const pattern = patternOf(String(params.pattern));
  if (pattern.length === 0) return 0;
  return Math.max(pattern[ctx.lineIndex % pattern.length], 0);
}
