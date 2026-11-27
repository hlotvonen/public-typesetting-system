import { extentOf, stretchesIn } from "./util.js";

// Text kept where it is, taking its room, but not shown: redacted, a bar
// over it; a blank, a rule under it to write on, so a worksheet comes out
// as long as with the answers in; or just left out.
export default {
  id: "hide",
  name: "Hide",
  ranged: true,
  params: {
    as: {
      type: "select", default: "blank", label: "As",
      options: [{ value: "blank", label: "A blank to fill in" }, { value: "redacted", label: "Redacted" }, { value: "nothing", label: "Nothing" }],
    },
    color: { type: "color", default: "#000000", label: "Color" },
    weight: { type: "number", default: 0.5, min: 0.1, max: 6, step: 0.05, unit: "length", label: "Rule weight" },
    offset: { type: "number", default: 2, min: -12, max: 12, step: 0.1, unit: "length", label: "Rule below the baseline" },
    padding: { type: "number", default: 0.5, min: 0, max: 6, step: 0.1, unit: "length", label: "Bar padding" },
  },

  decorate(line, ctx, params) {
    const shapes = [];
    for (const stretch of stretchesIn(line, params.ranges)) {
      for (const item of stretch.items) {
        item.paint = { ...item.paint, fill: "none", stroke: "none", underline: false, strikethrough: false };
      }
      const { x0, x1 } = stretch;
      if (params.as === "blank") {
        shapes.push({ kind: "rect", x: x0, y: -params.offset - params.weight / 2, width: x1 - x0, height: params.weight, fill: params.color });
      } else if (params.as === "redacted") {
        const { top, bottom } = extentOf(stretch.items);
        const pad = Math.max(params.padding, 0);
        shapes.push({ kind: "rect", x: x0 - pad, y: bottom - pad, width: x1 - x0 + 2 * pad, height: top - bottom + 2 * pad, fill: params.color });
      }
    }
    return shapes;
  },
};
