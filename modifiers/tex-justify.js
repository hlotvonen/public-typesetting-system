import { applyLimits, isWordSpace } from "./util.js";

// TeX's interword glue. Each word space shrinks and stretches by the
// paragraph's minimum and maximum word spacing, scaled by TeX's space factor:
// after punctuation spaces stretch more and shrink less, and after a sentence
// they also get extra natural space. Shrink is a hard limit; stretch isn't, so
// a line that needs more is still justified, at a badness over 100, like
// TeX's underfull lines. The last line isn't justified, as with \parfillskip.
//
// With a minimum of 67% and a maximum of 150% this is Computer Modern's glue
// (stretch 1/2 and shrink 1/3 of the space).
export default {
  id: "tex-justify",
  name: "TeX justify",
  params: {
    extraSpace: {
      type: "number", default: 0.33, min: 0, max: 1, step: 0.01,
      label: "Extra space after a sentence (× space)",
    },
    frenchSpacing: { type: "boolean", default: false, label: "French spacing (no space factor)" },
  },

  glue(line, ctx, params) {
    for (const e of line.expansions) {
      applyLimits(e);
      if (!isWordSpace(e)) continue;
      const { shrink, stretch } = e.limits;
      const f = params.frenchSpacing ? 1000 : spaceFactor(ctx.text, line.items[e.after + 1].char);
      e.stretch = stretch * f / 1000;
      e.shrink = shrink * 1000 / f;
      e.overstretch = true;
      if (f >= 2000) {
        e.natural += e.natural * params.extraSpace;
        e.kind = "sentence";
      }
    }
  },

  pins(line, ctx) {
    if (ctx.isLastLine) return [];
    return [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }];
  },
};

// Plain TeX's \sfcode table. 0 leaves the space factor as it is (closing
// quotes and brackets); 999 is for capitals, so "U.S." doesn't end a sentence.
const SFCODES = {
  ".": 3000, "?": 3000, "!": 3000, "…": 3000, "‽": 3000,
  ":": 2000, ";": 1500, ",": 1250,
  ")": 0, "]": 0, "'": 0, '"': 0, "’": 0, "”": 0, "»": 0, "›": 0,
};

function sfcode(char) {
  if (char in SFCODES) return SFCODES[char];
  return char !== char.toLowerCase() ? 999 : 1000;
}

// The space factor at the space at text[end], from the word before it, as
// TeX tracks it: a code over 1000 right after a capital only brings it back
// to 1000.
function spaceFactor(text, end) {
  let start = end;
  while (start > 0 && !/\s/.test(text[start - 1])) start--;
  let factor = 1000;
  for (const char of text.slice(start, end)) {
    const code = sfcode(char);
    if (code === 0) continue;
    factor = code > 1000 && factor < 1000 ? 1000 : code;
  }
  return factor;
}
