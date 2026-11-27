// The paragraph composer's settings from TeX, which InDesign doesn't have,
// so a paragraph gets them here, in the demo as in the plug-in.
//
// Looseness (TeX's \looseness): the paragraph set this many lines longer
// (or, negative, shorter) than its best, if it can be within the
// tolerance; the nearest it can, else.
//
// Emergency stretch (\emergencystretch): when the paragraph can't be set
// without a line stretched past the tolerance, it's set again as if each line
// could stretch this much more, in points, so the badness is shared by
// several lines rather than one taking it all. Lines are still set with the
// stretch they have.
//
// Demerits (\linepenalty, \adjdemerits, \doublehyphendemerits,
// \finalhyphendemerits): what a line costs besides its badness, a loose line
// beside a tight one, two hyphens in a row, and a hyphen on the next to last
// line. Paragraph composer only. The hyphens' default lower than TeX's
// 10000 and 5000, as Adobe's Paragraph Composer's are.
export default {
  id: "composer-settings",
  name: "Composer settings",

  params: {
    looseness: { type: "number", default: 0, min: -5, max: 5, step: 1, label: "Looseness (lines)" },
    emergencyStretch: { type: "number", default: 0, min: 0, max: 72, step: 0.1, label: "Emergency stretch (pt)" },
    linePenalty: { type: "number", default: 10, min: 0, max: 100, step: 1, label: "Line penalty" },
    adjacent: { type: "number", default: 10000, min: 0, max: 100000, step: 1000, label: "Adjacent demerits" },
    doubleHyphen: { type: "number", default: 1250, min: 0, max: 100000, step: 250, label: "Double hyphen demerits" },
    finalHyphen: { type: "number", default: 0, min: 0, max: 100000, step: 1000, label: "Final hyphen demerits" },
  },

  composerSettings(ctx, params) {
    return {
      looseness: params.looseness,
      emergencyStretch: params.emergencyStretch,
      demerits: { line: params.linePenalty, adjacent: params.adjacent, doubleHyphen: params.doubleHyphen, finalHyphen: params.finalHyphen },
    };
  },
};
