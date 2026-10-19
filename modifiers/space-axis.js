import { AXIS_POSITION, axisOf, isWordSpace, naturalCenters } from "./util.js";

// Pins a word space of each line to an axis, so those spaces stack into a
// straight vertical river. The axis runs at the position's share of the span
// (the center at 50%), and each line's word space is the one nearest the same
// share of the line (at natural spacing). The pin is required: a line only
// fits if both sides fit on their side of the axis. Lines without a word
// space are aligned to the axis's position.
export default {
  id: "space-axis",
  name: "Space axis",
  params: { position: AXIS_POSITION },

  pins(line, ctx, params) {
    const axis = axisOf(line, params);
    const expansion = nearestTo(line, axis.fraction);
    if (expansion < 0) return [];
    return [{ at: "expansion", expansion, x: axis.x, required: true }];
  },

  align(line, ctx, params) {
    const axis = axisOf(line, params);
    return nearestTo(line, axis.fraction) < 0 ? axis.fraction : undefined;
  },
};

// Index in line.expansions of the space whose natural center is nearest the
// fraction of the line's natural width, or -1.
function nearestTo(line, fraction) {
  const middle = line.naturalWidth * fraction;
  let best = -1;
  let bestDistance = Infinity;
  for (const { expansion, center } of naturalCenters(line)) {
    if (expansion === undefined || !isWordSpace(line.expansions[expansion])) continue;
    const distance = Math.abs(center - middle);
    if (distance < bestDistance) {
      best = expansion;
      bestDistance = distance;
    }
  }
  return best;
}
