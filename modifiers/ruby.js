import { restyle } from "./util.js";

// Ruby: a reading or gloss set small over (or under) the text it's
// applied to, its base, as Japanese sets furigana, in any script (the
// engine's ruby run attribute, engine.js's RUBY). Group ruby is one ruby
// over the whole base, never broken across lines; mono ruby a reading for
// each of its characters, the readings parted by spaces in the ruby text
// (じん るい over 人類), a line free to break between them. A base narrower
// than its ruby is spaced to its width (1:2:1, 1:1:1, justified, at its
// ends, or not at all), less what the ruby may reach over kana beside it;
// a wider base has the ruby set over it centered, at its start or end, or
// spread. The line makes room for it as for taller text. A character
// style (the demo's named ones) gives it its font, weight, OpenType
// features, all caps, small caps, horizontal scale, language and paint,
// and adds its tracking (not its size, superscript or baseline shift: the
// ruby's are its own); Own color, its color over that. Each range it's
// applied to has a ruby of its own, with its own text: apply it once for
// each base.
export default {
  id: "ruby",
  name: "Ruby",
  ranged: true,
  params: {
    text: { type: "text", default: "", label: "Ruby text" },
    kind: {
      type: "select", default: "group", label: "Kind",
      options: [{ value: "group", label: "Group" }, { value: "mono", label: "Mono" }],
    },
    position: {
      type: "select", default: "over", label: "Position",
      options: [{ value: "over", label: "Over" }, { value: "under", label: "Under" }],
    },
    size: { type: "number", default: 50, min: 10, max: 200, step: 1, label: "Size (% of the text's)" },
    gap: { type: "number", default: 0, min: -12, max: 24, step: 0.1, unit: "length", label: "Gap" },
    align: {
      type: "select", default: "center", label: "Over a wider base",
      options: [
        { value: "center", label: "Centered" }, { value: "start", label: "At its start" }, { value: "end", label: "At its end" },
        { value: "1-2-1", label: "Spread 1:2:1" }, { value: "1-1-1", label: "Spread 1:1:1" }, { value: "justify", label: "Justified" },
      ],
    },
    spread: {
      type: "select", default: "1-2-1", label: "Under a wider ruby",
      options: [
        { value: "1-2-1", label: "Spread 1:2:1" }, { value: "1-1-1", label: "Spread 1:1:1" }, { value: "justify", label: "Justified" },
        { value: "sides", label: "Space at its ends" }, { value: "none", label: "Not spaced" },
      ],
    },
    overhang: {
      type: "select", default: "ruby", label: "Over kana beside it",
      options: [
        { value: "none", label: "None" }, { value: "ruby", label: "1 ruby character" }, { value: "ruby-half", label: "1/2 ruby character" },
        { value: "base", label: "1 base character" }, { value: "base-half", label: "1/2 base character" }, { value: "any", label: "No limit" },
      ],
    },
    tracking: { type: "number", default: 0, min: -500, max: 1000, step: 1, label: "Tracking (1/1000 em)" },
    style: { type: "characterStyle", default: "", label: "Character style" },
    colored: { type: "boolean", default: false, label: "Own color" },
    color: { type: "color", default: "#d6336c", label: "Color" },
  },

  styleRuns(runs, ctx, params) {
    if (!/\S/u.test(params.text ?? "")) return runs;
    // A character style's font, weight, features, caps, horizontal scale,
    // language and paint, its own color over it; its tracking added to the ruby's.
    const look = params.style && typeof params.style === "object" ? params.style : null;
    const paint = { ...look?.paint, ...(params.colored ? { fill: params.color } : {}) };
    const ruby = {
      text: params.text, kind: params.kind, position: params.position, size: params.size / 100, gap: params.gap,
      align: params.align, spread: params.spread, overhang: params.overhang, tracking: (Number(params.tracking) || 0) + (Number(look?.tracking) || 0),
      ...(look ? {
        font: look.font ?? null, variations: look.variations ?? null, features: look.features ?? [],
        allCaps: look.allCaps === true, smallCaps: look.smallCaps ?? null, horizontalScale: look.horizontalScale ?? 1, language: look.language ?? null,
      } : {}),
      paint: Object.keys(paint).length > 0 ? paint : null,
    };
    for (const range of params.ranges ?? [{ start: 0, end: ctx.text.length }]) {
      runs = restyle(runs, range.start, range.end, { ruby });
    }
    return runs;
  },
};
