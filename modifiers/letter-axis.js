import { AXIS_POSITION, axisFraction, axisOf, eachNaturalCenter } from "./util.js";

// Like space axis, but the anchor is a letter: the occurrence nearest the
// axis position's share of each line (at natural spacing) is pinned, by its
// center, to the axis. The pin is required, so a line only fits if both sides
// fit. Lines without the letter are aligned to the axis's position.
export default {
  id: "letter-axis",
  name: "Letter axis",
  params: {
    letter: { type: "text", default: "a", label: "Letter" },
    matchCase: { type: "boolean", default: false, label: "Match case" },
    position: AXIS_POSITION,
  },

  pins(line, ctx, params) {
    const axis = axisOf(line, params);
    const item = nearestTo(line, ctx.text, params, axis.fraction);
    if (item < 0) return [];
    return [{ at: "item", item, x: axis.x, required: true }];
  },

  // A line its pin holds doesn't use align, so it needn't know whether it has one.
  align(line, ctx, params) {
    return axisOf(line, params).fraction;
  },

  // For the engine's fast path (fast.js): pins the letter to the axis, as
  // pins does; without a letter, only aligns.
  fast(params) {
    const letter = params.letter.slice(0, 1);
    return letter ? { axis: axisFraction(params), letter, matchCase: Boolean(params.matchCase) } : {};
  },
};

// Index in line.items of the matching item whose natural center is nearest
// the fraction of the line's natural width, or -1.
function nearestTo(line, text, params, fraction) {
  const letter = params.letter.slice(0, 1);
  if (!letter) return -1;
  const normalize = (s) => (params.matchCase ? s : s.toLowerCase());
  const target = normalize(letter);
  const middle = line.naturalWidth * fraction;

  const { items } = line;
  let best = -1;
  let bestDistance = Infinity;
  eachNaturalCenter(line, (item, expansion, center) => {
    if (item < 0 || normalize(text[items[item].char] ?? "") !== target) return;
    const distance = Math.abs(center - middle);
    if (distance < bestDistance) {
      best = item;
      bestDistance = distance;
    }
  });
  return best;
}
