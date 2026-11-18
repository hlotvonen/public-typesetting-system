import { AXIS_POSITION, axisOf } from "./util.js";

// Like center on a word space, but the anchor is a letter: the occurrence nearest the
// axis position's share of each line (at natural spacing) is pinned, by its
// center, to the axis. The pin is required, so a line only fits if both sides
// fit. Lines without the letter are aligned to the axis's position.
export default {
  id: "center-on-letter",
  name: "Center on a letter",
  params: {
    letter: { type: "text", default: "a", label: "Letter" },
    matchCase: { type: "boolean", default: false, label: "Match case" },
    position: AXIS_POSITION,
  },

  pins(line, ctx, params) {
    const letter = params.letter.slice(0, 1);
    if (!letter) return [];
    const axis = axisOf(line, params);
    return [{ at: "letter", letter, matchCase: Boolean(params.matchCase), near: axis.fraction, x: axis.x, required: true }];
  },

  // A line its pin holds doesn't use align, so it needn't know whether it has one.
  align(line, ctx, params) {
    return axisOf(line, params).fraction;
  },
};
