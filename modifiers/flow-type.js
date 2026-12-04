import { RUN_LEADING, leadingFor, restyle } from "./util.js";

// FlowType (after FlowType 1.0, an InDesign script by Beetroot design
// group, labs.beetrootdesign.com, MIT License): the text's letters
// changing in a wave, from one value to another and back: each
// character's place in the text it's applied to (spaces counted) gives it
// an amount from 0 to 1, along a cosine (curve) or straight (line), the
// waves half a wave long each
// `waves` over the text, moved on by `offset` quarter waves. Its size, from
// one size to another (if Size is on: in points, as the script sets it);
// tracking, horizontal and vertical scale from one value to another, over
// the text's own; its baseline raised by up to the most. Skew follows the
// cosine from -1 to 1 times the most, as the script's does, either way.
// Changing the size, tracking, scale or baseline sets each character on its
// own, without kerning or ligatures.
export default {
  id: "flow-type",
  name: "FlowType",
  ranged: true,
  params: {
    shape: {
      type: "select", default: "curve", label: "Shape",
      options: [{ value: "curve", label: "Curve" }, { value: "line", label: "Line" }],
    },
    waves: { type: "number", default: 1, min: 0.1, max: 50, step: 0.1, label: "Half waves over the text" },
    offset: { type: "number", default: 0, min: 0, max: 50, step: 0.1, label: "Offset (quarter waves)" },
    sizing: { type: "boolean", default: false, label: "Size" },
    sizeFrom: { type: "number", default: 12, min: 1, max: 400, step: 0.1, unit: "size", label: "Size from" },
    sizeTo: { type: "number", default: 24, min: 1, max: 400, step: 0.1, unit: "size", label: "Size to" },
    baseline: { type: "number", default: 0, min: -100, max: 100, step: 0.1, unit: "length", label: "Baseline shift" },
    trackingFrom: { type: "number", default: 0, min: -100, max: 1000, step: 1, label: "Tracking from (1/1000 em)" },
    trackingTo: { type: "number", default: 0, min: -100, max: 1000, step: 1, label: "Tracking to (1/1000 em)" },
    scaleXFrom: { type: "number", default: 100, min: 1, max: 500, step: 1, label: "Horizontal scale from (%)" },
    scaleXTo: { type: "number", default: 100, min: 1, max: 500, step: 1, label: "Horizontal scale to (%)" },
    scaleYFrom: { type: "number", default: 100, min: 1, max: 500, step: 1, label: "Vertical scale from (%)" },
    scaleYTo: { type: "number", default: 100, min: 1, max: 500, step: 1, label: "Vertical scale to (%)" },
    skew: { type: "number", default: 0, min: 0, max: 85, step: 0.1, label: "Skew (°)" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    const sizing = params.sizing;
    const tracking = params.trackingFrom !== 0 || params.trackingTo !== 0;
    const scaleX = params.scaleXFrom !== 100 || params.scaleXTo !== 100;
    const baseline = params.baseline !== 0;
    if (!sizing && !tracking && !scaleX && !baseline) return runs;
    forEachChar(ctx.text, params, (char, amount) => {
      const run = runs.find((each) => each.start <= char && char < each.end);
      if (!run) return;
      const attributes = {};
      if (sizing) Object.assign(attributes, { fontSize: between(params.sizeFrom, params.sizeTo, amount), ...leadingFor(params) });
      if (tracking) attributes.tracking = (run.tracking ?? 0) + between(params.trackingFrom, params.trackingTo, amount);
      if (scaleX) attributes.horizontalScale = (run.horizontalScale ?? 1) * between(params.scaleXFrom, params.scaleXTo, amount) / 100;
      if (baseline) attributes.baselineShift = (run.baselineShift ?? 0) + params.baseline * amount;
      runs = restyle(runs, char, char + 1, attributes);
    });
    return runs;
  },

  decorate(line, ctx, params) {
    const scaleY = params.scaleYFrom !== 100 || params.scaleYTo !== 100;
    if (!scaleY && !(params.skew !== 0)) return [];
    const paints = new Map();
    forEachChar(ctx.text, params, (char, amount, skew) => paints.set(char, {
      verticalScale: between(params.scaleYFrom, params.scaleYTo, amount) / 100, skew: skew * params.skew,
    }));
    for (const item of line.items) {
      const own = paints.get(item.char);
      if (!own) continue;
      const paint = item.paint ?? {};
      item.paint = {
        ...paint,
        ...(scaleY ? { verticalScale: (paint.verticalScale ?? 1) * own.verticalScale } : {}),
        ...(own.skew !== 0 ? { skew: (paint.skew ?? 0) + own.skew } : {}),
      };
    }
    return [];
  },
};

const between = (from, to, amount) => from + (to - from) * amount;

// Each character in the ranges with its amount, 0 to 1, and its skew's, -1
// to 1, as the script works them out: n its index from its range's start,
// of the range's count.
function forEachChar(text, params, visit) {
  for (const range of params.ranges ?? [{ start: 0, end: text.length }]) {
    const count = range.end - range.start;
    const span = Math.max(count - 1, 1);
    const step = (params.waves * Math.PI) / span;
    const phase = Math.PI + (params.offset * Math.PI) / 2;
    for (let n = 0; n < count; n++) {
      const cosine = Math.cos(n * step + phase);
      const amount = params.shape === "line"
        ? Math.abs(1 - Math.abs(((n * params.waves) / span + params.offset / 2 + 1) % 4 - 2))
        : (cosine + 1) / 2;
      visit(range.start + n, amount, cosine);
    }
  }
}
