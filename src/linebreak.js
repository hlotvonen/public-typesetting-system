// Line breaks (UAX #14) for the engine, by @cto.af/linebreak: what compose()
// takes as options.lineBreaks. Like the shaper and bidi, it's passed in, so
// the engine stays pure and a port can use ICU's BreakIterator or its host's
// own.
//
// lineBreaks = {
//   breaks(text, { strictness, language }) → [{ at, required, inside }],
//     // at: a UTF-16 index where a line may start, in order, not the text's
//     // end; required: a mandatory break (UAX #14's LB4–LB6); inside: only as
//     // a fallback, between the letters of a Korean word (below)
// }
//
// strictness, as CSS line-break: "strict" (the default) is UAX #14 as it is,
// where small kana and the prolonged sound mark (class CJ) don't start a
// line, as JLReq and InDesign's Hard kinsoku want; "normal" lets them
// (CJ as ID); "loose", for short lines in Chinese and Japanese, also breaks
// as CSS Text 3 lets it: before hyphens (‐ – 〜 ゠) and iteration marks
// (々 〻 ゝ ゞ ヽ ヾ), between two inseparable characters (……), and after an
// ideograph before centred punctuation (・ ： ； ！ ？ ‼ …) or a wide suffix
// (％ ° ℃), or after a wide prefix (＄ ￥ №) before one. language: the
// paragraph's, BCP 47.
//
// Words without spaces between them (Thai, Lao, Khmer, Myanmar: class SA)
// get no breaks inside from UAX #14; they break between the words
// Intl.Segmenter finds, which depends on the browser's dictionaries.
//
// Korean breaks at spaces, and inside a word only when it must (the engine's
// "inside" breaks, which the Line breaks (Korean) modifier tunes): what's
// written without a space is one word. So wherever Hangul is involved,
// breaks UAX #14 allows are marked inside: between two syllables, a
// syllable and an ideograph (Hanja), a syllable and an opening bracket or
// quote ("사람(人)"). There are none between a syllable and a Latin letter
// or digit ("API를", "3개"), nor after closing punctuation ("(人)이"), which
// would start a line with a particle. In a paragraph in Korean (ko), breaks
// between two ideographs are inside too. After a dash or a slash, UAX #14's
// breaks stand.
//
// lineBreaksOf(library) → lineBreaks, around the library's module, which its
// user imports from wherever they like:
//
//   import * as linebreak from "@cto.af/linebreak";
//   const lineBreaks = lineBreaksOf(linebreak);
//
// so this file imports nothing from outside PTS. Without options.lineBreaks,
// lines break after spaces, tabs and dashes between words, at hyphenation
// points, and between Hangul syllables.

export function lineBreaksOf(library, Segmenter = globalThis.Intl?.Segmenter) {
  const { Rules, LineBreak, LineBreakClasses: C, PASS } = library;
  const strict = new Rules();
  const normal = new Rules();
  // CJ is resolved to NS before any rule runs; normal makes it ID.
  normal.rules.unshift(function normalCJ(state) {
    if (state.next.cls === C.NS && LineBreak.get(state.next.cp) === C.CJ) state.next.cls = C.ID;
    return PASS;
  });
  const HANGUL = new Set([C.H2, C.H3, C.JL, C.JV, C.JT]);
  const LETTER = new Set([C.AL, C.HL, C.NU, C.AI]);
  const OPENING = new Set([C.OP, C.QU, C.PR]);
  const CLOSING = new Set([C.CL, C.CP, C.QU, C.EX, C.IS, C.PO]);
  const ATTACHED = new Set([C.CM, C.ZWJ]);
  const segmenters = new Map();
  const segmenterFor = (language) => {
    if (!Segmenter) return null;
    if (!segmenters.has(language)) {
      let segmenter;
      try { segmenter = new Segmenter(language || undefined, { granularity: "word" }); } catch { segmenter = new Segmenter(undefined, { granularity: "word" }); }
      segmenters.set(language, segmenter);
    }
    return segmenters.get(language);
  };

  // The class of the character before k, past the marks on it (LB9).
  const classBefore = (text, k) => {
    while (k > 0) {
      const j = k >= 2 && isLow(text.charCodeAt(k - 1)) && isHigh(text.charCodeAt(k - 2)) ? k - 2 : k - 1;
      const cls = LineBreak.get(text.codePointAt(j));
      if (!ATTACHED.has(cls)) return cls;
      k = j;
    }
    return null;
  };

  // The breaks loose adds to normal's (CSS Text 3, line-break: loose), where
  // the character before isn't one no line may end with (an opening bracket
  // or quote, a no-break space, a joiner) nor a space, after which a line
  // may break already.
  const LOOSE_BEFORE = new Set([..."‐–〜゠々〻ゝゞヽヾ"].map((c) => c.codePointAt(0)));
  const CENTRED = new Set([..."・：；･‼⁇⁈⁉！？"].map((c) => c.codePointAt(0)));
  const HOLDS = new Set([C.OP, C.QU, C.GL, C.WJ, C.ZW, C.SP, C.BK, C.CR, C.LF, C.NL]);
  const IDEOGRAPHIC = new Set([C.ID, C.CJ]);
  const looseBreaks = (text) => {
    const extra = [];
    let k = 0;
    for (const char of text) {
      const cp = char.codePointAt(0);
      const cls = LineBreak.get(cp);
      const before = k > 0 ? classBefore(text, k) : null;
      const previous = k > 0 ? previousCodePoint(text, k) : null;
      if (before !== null && !HOLDS.has(before) && !ATTACHED.has(cls)) {
        const ideograph = IDEOGRAPHIC.has(before);
        if (LOOSE_BEFORE.has(cp) || (cls === C.IN && before === C.IN)
          || (ideograph && (CENTRED.has(cp) || (cls === C.PO && isWide(cp))))
          || (before === C.PR && isWide(previous) && IDEOGRAPHIC.has(cls))) {
          extra.push({ position: k, required: false });
        }
      }
      k += char.length;
    }
    return extra;
  };
  // The code point before k, past the marks on it.
  const previousCodePoint = (text, k) => {
    while (k > 0) {
      const j = k >= 2 && isLow(text.charCodeAt(k - 1)) && isHigh(text.charCodeAt(k - 2)) ? k - 2 : k - 1;
      const cp = text.codePointAt(j);
      if (!ATTACHED.has(LineBreak.get(cp))) return cp;
      k = j;
    }
    return null;
  };

  return {
    breaks(text, { strictness = "strict", language = "" } = {}) {
      const korean = /^ko(?:-|$)/i.test(language ?? "");
      const loose = strictness === "loose";
      const rules = strictness === "normal" || loose ? normal : strict;
      const allowed = [...rules.breaks(text)];
      if (loose) allowed.push(...looseBreaks(text));
      const found = [];
      for (const { position: at, required } of allowed) {
        if (at >= text.length) continue;
        const before = classBefore(text, at);
        const after = LineBreak.get(text.codePointAt(at));
        if (!required && (HANGUL.has(before) || HANGUL.has(after))) {
          const other = HANGUL.has(before) ? after : before;
          if (HANGUL.has(other) || other === C.ID || (HANGUL.has(before) && OPENING.has(after))) {
            found.push({ at, required, inside: true });
          } else if (!LETTER.has(other) && !(HANGUL.has(after) && CLOSING.has(before))) {
            found.push({ at, required, inside: false });
          }
          continue;
        }
        found.push({ at, required, inside: !required && korean && before === C.ID && after === C.ID });
      }
      // Between the words of a run of class SA.
      const segmenter = segmenterFor(language ?? "");
      if (segmenter) {
        for (const [start, end] of runsOf(text, (cp) => LineBreak.get(cp) === C.SA)) {
          for (const { index } of segmenter.segment(text.slice(start, end))) {
            if (index > 0) found.push({ at: start + index, required: false, inside: false });
          }
        }
      }
      found.sort((a, b) => a.at - b.at);
      return found.filter((brk, n) => n === 0 || brk.at !== found[n - 1].at);
    },
  };
}

// East Asian Width Ambiguous, Fullwidth or Wide, for the suffixes (PO) and
// prefixes (PR) loose breaks beside: the fullwidth forms and the ambiguous
// ones of those classes. JavaScript's regular expressions can't ask for
// East_Asian_Width.
const AMBIGUOUS_AFFIXES = new Set([..."°‰′″‴℃℉±№€∓"].map((c) => c.codePointAt(0)));
const isWide = (cp) => cp !== null && ((cp >= 0xff01 && cp <= 0xff60) || (cp >= 0xffe0 && cp <= 0xffe6) || AMBIGUOUS_AFFIXES.has(cp));

const isHigh = (unit) => unit >= 0xd800 && unit <= 0xdbff;
const isLow = (unit) => unit >= 0xdc00 && unit <= 0xdfff;

// The runs of code points that pass test, as [start, end) in UTF-16 units.
function runsOf(text, test) {
  const runs = [];
  let start = -1;
  let k = 0;
  for (const char of text) {
    const inRun = test(char.codePointAt(0));
    if (inRun && start < 0) start = k;
    if (!inRun && start >= 0) {
      runs.push([start, k]);
      start = -1;
    }
    k += char.length;
  }
  if (start >= 0) runs.push([start, k]);
  return runs;
}
