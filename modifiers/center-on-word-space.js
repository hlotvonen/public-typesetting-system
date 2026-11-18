import { AXIS_POSITION, axisOf } from "./util.js";

// Pins a word space of each line to an axis, so those spaces stack into a
// straight vertical river. The axis runs at the position's share of the span
// (the center at 50%), and each line's word space is the one nearest the same
// share of the line (at natural spacing). The pin is required: a line only
// fits if both sides fit on their side of the axis. Lines without a word
// space are aligned to the axis's position.
export default {
  id: "center-on-word-space",
  name: "Center on a word space",
  params: { position: AXIS_POSITION },

  pins(line, ctx, params) {
    const axis = axisOf(line, params);
    return [{ at: "space", near: axis.fraction, x: axis.x, required: true }];
  },

  // A line its pin holds doesn't use align, so it needn't know whether it has one.
  align(line, ctx, params) {
    return axisOf(line, params).fraction;
  },
};
