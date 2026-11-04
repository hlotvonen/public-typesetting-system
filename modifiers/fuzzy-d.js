import softJustify from "./soft-justify.js";

// Soft justify, with a tolerance zone that is wider at the paragraph's start
// and end: the first and last lines may end up to `endZone` short of the
// edge, and the zone narrows to the middle zone over Ramp, a share of the
// paragraph's lines from each end. The middle zone is Soft justify's, set
// above it in the stack; alone, 6 pt. So the paragraph's edge is loose at its
// ends and firm in its middle, a fuzzy D.
//
// Form is how the zone narrows: D in a straight line, Round in a quarter
// circle, and Hourglass the other way round, from the middle zone at the
// ends to Zone at the ends further in. At the start and At the end say at
// which ends. So, with both, D at 50% is an arrow (>), Round at 50% a half
// circle; with one, D at 100% makes lines get longer (◣, the start) or
// shorter (◤, the end) down the whole paragraph. Where ramps from both ends
// meet, the wider zone is kept.
//
// A wider zone only lets a line stay short; with Shape, lines near the ends
// also aim to: each line's target room is Shape's share of how much wider
// its zone is than the middle's, and the composer weighs a line's distance
// from its target, either way, instead of from the edge. At 0% lines only
// may end short, as in Soft justify; at 100% they aim for the full ramp.
// The last line itself is never stretched, as in Soft justify, and the end
// ramp starts at the line before it; with Last line too, the last line is
// set as the others and the ramp starts at it.
//
// A line's place in the paragraph is estimated from how many characters are
// left after it, at as many a line as the lines so far hold. A line's zone
// depends only on where it is in the paragraph, not on the lines before it,
// so the paragraph composer stays as quick as with Soft justify.
export default {
  id: "fuzzyD",
  name: "Fuzzy D",

  params: {
    form: {
      type: "select", default: "d", label: "Form",
      options: [
        { value: "d", label: "D" },
        { value: "round", label: "Round" },
        { value: "hourglass", label: "Hourglass" },
      ],
    },
    endZone: { type: "number", default: 48, min: 0, max: 1000, step: 1, label: "Zone at the ends (pt)" },
    ramp: { type: "number", default: 30, min: 1, max: 100, step: 1, label: "Ramp (% of lines)" },
    start: { type: "boolean", default: true, label: "At the start" },
    end: { type: "boolean", default: true, label: "At the end" },
    shape: { type: "number", default: 50, min: 0, max: 100, step: 5, label: "Shape (%)" },
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(line, ctx, params) {
    const middle = Number.isFinite(line.ragZone) ? line.ragZone : ALONE;
    const zone = zoneOf(line, ctx, { ...params, zone: middle });
    softJustify.glue(line, ctx, { zone, lastLine: params.lastLine });
    line.ragTarget = (params.shape / 100) * Math.max(zone - middle, 0);
  },

  // The zone glue set, unless a later modifier's glue took it out.
  pins(line, ctx, params) {
    const zone = Number.isFinite(line.ragZone) ? line.ragZone : zoneOf(line, ctx, { ...params, zone: ALONE });
    return softJustify.pins(line, ctx, { zone, lastLine: params.lastLine });
  },
};

// The middle zone with no Soft justify above.
const ALONE = 6;

// How far a ramp widens the zone toward Zone at the ends, 1 at its end of
// the paragraph to 0 at x = 1, the ramp's length in.
const RAMPS = {
  d: (x) => Math.max(1 - x, 0),
  round: (x) => (x < 1 ? 1 - Math.sqrt(1 - (1 - x) ** 2) : 0),
};

// The line's zone: the widest the ramps at its ends give it.
function zoneOf(line, ctx, params) {
  const { zone, endZone } = params;
  const length = Math.max(params.ramp, 1) / 100;
  const ramp = RAMPS[params.form] ?? RAMPS.d;
  const u = placeOf(line, ctx, params);
  let widen = 0;
  if (params.start) widen = Math.max(widen, ramp(u / length));
  if (params.end) widen = Math.max(widen, ramp((1 - u) / length));
  if (params.form === "hourglass") widen = 1 - widen;
  return zone + (endZone - zone) * widen;
}

// Where the line is, 0 at the first line to 1 at the last: the last the one
// before the paragraph's own, as that is never stretched, unless Last line too.
function placeOf(line, ctx, params) {
  let end = -1;
  for (const item of line.items) if (item.char > end) end = item.char;
  const perLine = (end + 1) / (ctx.lineIndex + 1);
  const left = ctx.text.length - (end + 1);
  const after = ctx.isLastLine || perLine <= 0 ? 0 : Math.max(Math.ceil(left / perLine), 1);
  let last = ctx.lineIndex + after;
  if (!params.lastLine) {
    last -= 1;
    if (ctx.isLastLine) return 1;
  }
  return last > 0 ? Math.min(ctx.lineIndex / last, 1) : 0;
}
