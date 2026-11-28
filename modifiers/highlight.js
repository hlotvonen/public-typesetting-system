import { extentOf, stretchesIn } from "./util.js";

// A highlight behind text, or a box around it, as a character style applies
// it: on each line, one shape over the text there, from its letters' top to
// their bottom and a padding out, at the sides and over and under. Where the text goes on to another line,
// that end is left open, or closed as if it ended there. The fill is behind
// its line's text, or behind all the text, so where lines overlap (tight
// leading, a padding over and under) it doesn't cover the letters of the
// line before; the outline over the text, or behind either. Behind all
// the text, the outline is over the fill.
export default {
  id: "highlight",
  name: "Highlight",
  ranged: true,
  params: {
    shape: {
      type: "select", default: "fill", label: "Shape",
      options: [{ value: "fill", label: "Fill" }, { value: "outline", label: "Outline" }, { value: "both", label: "Fill and outline" }],
    },
    color: { type: "color", default: "#ffe066", label: "Fill" },
    opacity: { type: "number", default: 100, min: 0, max: 100, step: 1, label: "Fill opacity (%)" },
    outline: { type: "color", default: "#000000", label: "Outline" },
    weight: { type: "number", default: 0.5, min: 0, max: 6, step: 0.05, unit: "length", label: "Outline weight" },
    padding: { type: "number", default: 1, min: 0, max: 12, step: 0.1, unit: "length", label: "Padding at the sides" },
    paddingY: { type: "number", default: 1, min: 0, max: 12, step: 0.1, unit: "length", label: "Padding over and under" },
    radius: { type: "number", default: 0, min: 0, max: 12, step: 0.1, unit: "length", label: "Corner radius" },
    behind: {
      type: "select", default: "line", label: "Fill drawn",
      options: [{ value: "line", label: "Behind its line's text" }, { value: "all", label: "Behind all the text" }],
    },
    outlineBehind: {
      type: "select", default: "over", label: "Outline drawn",
      options: [{ value: "over", label: "Over the text" }, { value: "line", label: "Behind its line's text" }, { value: "all", label: "Behind all the text" }],
    },
    breaks: {
      type: "select", default: "open", label: "Where a line breaks it",
      options: [{ value: "open", label: "Leave the end open" }, { value: "close", label: "Close each line's part" }],
    },
  },

  decorate(line, ctx, params) {
    const shapes = [];
    const rtl = line.direction === "rtl";
    for (const stretch of stretchesIn(line, params.ranges)) {
      const { top, bottom } = extentOf(stretch.items);
      const pad = Math.max(params.padding, 0);
      const padY = Math.max(params.paddingY ?? params.padding, 0);
      const [x0, x1, y0, y1] = [stretch.x0 - pad, stretch.x1 + pad, bottom - padY, top + padY];
      // Whether the text goes on past each end, on another line: its
      // range has more than spaces before the stretch's start or after its end.
      const range = params.ranges?.find((r) => r.start <= stretch.start && stretch.start < r.end);
      const goesOn = (from, to) => from < to && /\S/u.test(ctx.text.slice(from, to));
      const before = params.breaks === "open" && range ? goesOn(range.start, stretch.start) : false;
      const after = params.breaks === "open" && range ? goesOn(stretch.end, range.end) : false;
      const [left, right] = rtl ? [!after, !before] : [!before, !after];
      const r = Math.max(Math.min(params.radius, (x1 - x0) / 2, (y1 - y0) / 2), 0);
      if (params.shape !== "outline") {
        shapes.push({ kind: "path", d: boxPath(x0, y0, x1, y1, r, left, right, false), fill: params.color, opacity: params.opacity / 100, layer: params.behind === "all" ? "back" : "under" });
      }
      if (params.shape !== "fill" && params.weight > 0) {
        const layer = { line: "under", all: "back" }[params.outlineBehind];
        shapes.push({ kind: "path", d: boxPath(x0, y0, x1, y1, r, left, right, true), fill: "none", stroke: params.outline, strokeWidth: params.weight, ...(layer ? { layer } : {}) });
      }
    }
    return shapes;
  },
};

// A box from (x0, y0) to (x1, y1), y up, its corners rounded on the sides
// it's closed on (left, right). As an outline, an open side isn't drawn.
function boxPath(x0, y0, x1, y1, r, left, right, outline) {
  const L = left ? r : 0;
  const R = right ? r : 0;
  const f = (v) => Math.round(v * 100) / 100;
  const arc = (radius, x, y) => (radius > 0 ? `A${f(radius)} ${f(radius)} 0 0 1 ${f(x)} ${f(y)}` : "");
  if (!outline || (left && right)) {
    return `M${f(x0 + L)} ${f(y0)}H${f(x1 - R)}${arc(R, x1, y0 + R)}V${f(y1 - R)}${arc(R, x1 - R, y1)}`
      + `H${f(x0 + L)}${arc(L, x0, y1 - L)}V${f(y0 + L)}${arc(L, x0 + L, y0)}Z`;
  }
  if (left) return `M${f(x1)} ${f(y1)}H${f(x0 + L)}${arc(L, x0, y1 - L)}V${f(y0 + L)}${arc(L, x0 + L, y0)}H${f(x1)}`;
  if (right) return `M${f(x0)} ${f(y0)}H${f(x1 - R)}${arc(R, x1, y0 + R)}V${f(y1 - R)}${arc(R, x1 - R, y1)}H${f(x0)}`;
  return `M${f(x0)} ${f(y0)}H${f(x1)}M${f(x0)} ${f(y1)}H${f(x1)}`;
}
