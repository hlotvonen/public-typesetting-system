import { stretchesIn } from "./util.js";

// Text colored from one color to another: across the column, left to
// right, each letter by where it is on its line; or along the text, from
// its first letter to its last, whichever lines it's on.
export default {
  id: "gradient",
  name: "Gradient",
  ranged: true,
  params: {
    from: { type: "color", default: "#d6336c", label: "From" },
    to: { type: "color", default: "#1c7ed6", label: "To" },
    along: {
      type: "select", default: "line", label: "Along",
      options: [{ value: "line", label: "The column, left to right" }, { value: "text", label: "The text, start to end" }],
    },
  },

  decorate(line, ctx, params) {
    const ranges = params.ranges ?? [{ start: 0, end: ctx.text.length }];
    const { x0, x1 } = line.span ?? { x0: 0, x1: 1 };
    for (const stretch of stretchesIn(line, params.ranges)) {
      let char = stretch.start;
      for (const item of stretch.items) {
        if (item.char >= 0) char = item.char;
        let t;
        if (params.along === "text") {
          const range = ranges.find((r) => r.start <= char && char < r.end) ?? ranges[0];
          t = range.end - 1 > range.start ? (char - range.start) / (range.end - 1 - range.start) : 0;
        } else {
          t = x1 > x0 ? (item.x + (item.drawnWidth ?? item.width) / 2 - x0) / (x1 - x0) : 0;
        }
        item.paint = { ...item.paint, fill: mix(params.from, params.to, Math.min(Math.max(t, 0), 1)), tint: 1 };
      }
    }
    return [];
  },
};

// The color t of the way from a to b, in sRGB: a hex color (#rgb or
// #rrggbb); others aren't mixed, a below the middle and b above it.
export function mix(a, b, t) {
  const [p, q] = [rgbOf(a), rgbOf(b)];
  if (!p || !q) return t < 0.5 ? a : b;
  const hex = (v) => Math.round(v).toString(16).padStart(2, "0");
  return `#${p.map((v, k) => hex(v + (q[k] - v) * t)).join("")}`;
}

function rgbOf(color) {
  const short = /^#([0-9a-f])([0-9a-f])([0-9a-f])$/i.exec(color ?? "");
  if (short) return short.slice(1).map((h) => parseInt(h + h, 16));
  const long = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(color ?? "");
  return long ? long.slice(1).map((h) => parseInt(h, 16)) : null;
}
