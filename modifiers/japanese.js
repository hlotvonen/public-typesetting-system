// How Japanese lines break, space and set their punctuation (JLReq).
//
// Kinsoku: Strict (the default, as InDesign's Hard kinsoku set and JLReq)
// doesn't start a line with a small kana (ゃ, ッ) or the prolonged sound mark
// (ー); Normal (CSS's default, InDesign's Soft set) does; Loose (CSS's, for
// short lines, as in newspapers) also breaks before 々, ゝ, 〜 and ・ ： ！ ？,
// and inside …… . None starts a line with a closing bracket, a comma or a
// full stop, nor ends one with an opening bracket. Needs where lines may break from Unicode's line breaking
// rules (the engine's lineBreaks option).
//
// Japanese–Western spacing: the quarter em between a kanji or kana and a
// Latin letter or digit beside it (JLReq 3.2.6), shrinking to an eighth and
// stretching to a half when justified. Off sets them solid.
//
// Between characters, max: how far a justified line may widen the gaps
// between two kanji or kana, in ems, after its word spaces and its
// Japanese–Western spacing. A line with no word spaces widens them further.
//
// Punctuation's half em (a bracket's, a comma's: its aki, in its glyph
// beside its ink), at a line's start and end (JLReq 3.1.5, 3.1.9):
// - Line head: an opening bracket starting a line is set Solid (JIS X 4051,
//   and most publishers: no line starts with space), keeps its Half em, or
//   keeps it only on a paragraph's first line (Half em on first lines, as
//   novels set dialogue: with no first-line indent);
// - Line end: a closing bracket, comma, full stop or middle dot ending a line
//   keeps its half em, dropped all at once when the line won't fit with it
//   (JLReq), or JIS X 4051's: full stops keep theirs, the others are solid;
// - Hang commas and full stops: one may hang past the line's end rather than
//   the line be tightened to fit it (ぶら下げ).
// Inside a line, justifying tightens the space around middle dots, then
// beside brackets and commas, to solid; never a full stop's.
//
// Line adjustment (JLReq 3.8.2): Push in first (InDesign's default) never
// sends a character to the next line when the line can take it by
// shrinking; Best for the paragraph weighs pushing in and pushing out as
// the composer weighs any lines.
export default {
  id: "japanese",
  name: "Japanese",

  params: {
    strictness: {
      type: "select", default: "strict",
      options: [
        { value: "strict", label: "Strict" },
        { value: "normal", label: "Normal" },
        { value: "loose", label: "Loose" },
      ],
      label: "Kinsoku",
    },
    mixedSpacing: { type: "boolean", default: true, label: "Japanese–Western spacing" },
    gapMax: { type: "number", default: 0.25, min: 0, max: 1, step: 0.01, label: "Between characters, max (em)" },
    lineHead: {
      type: "select", default: "solid",
      options: [
        { value: "solid", label: "Solid" },
        { value: "half", label: "Half em" },
        { value: "first-half", label: "Half em on first lines" },
      ],
      label: "Opening bracket at line head",
    },
    lineEnd: {
      type: "select", default: "jlreq",
      options: [
        { value: "jlreq", label: "Half em, solid if tight (JLReq)" },
        { value: "jis", label: "JIS X 4051" },
      ],
      label: "Punctuation at line end",
    },
    hang: { type: "boolean", default: false, label: "Hang commas and full stops" },
    adjust: {
      type: "select", default: "push-in-first",
      options: [
        { value: "push-in-first", label: "Push in first" },
        { value: "cost", label: "Best for the paragraph" },
      ],
      label: "Line adjustment",
    },
  },

  languageSettings(ctx, params) {
    return {
      lineBreak: params.strictness,
      cjk: {
        autospace: params.mixedSpacing, max: params.gapMax, lineHead: params.lineHead, lineEnd: params.lineEnd, hang: params.hang,
        adjust: params.adjust,
      },
    };
  },
};
