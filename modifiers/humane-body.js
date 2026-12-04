import { inRanges } from "./util.js";
import { rand } from "./humane-title.js";

// Humane Type's Body (after Humane Type v1.5, an InDesign script by
// Beetroot design group, labs.beetrootdesign.com, CC BY 4.0): lines as if
// written by hand. The script sets each line of a frame
// on a path of its own: from where the line starts, level to where it ends,
// then bending down to the frame's right edge, lower there by up to the
// droop; the path moved left or right by up to the shift, and down by a
// drift that adds up from line to line (each line from 2 points up to the
// drift down, more). Here each line is drawn so, set as it was: its letters
// moved onto the path, each turned to it as text on a path is. The amounts
// are as the script draws them, its rand(min, max) a number from min up to
// max + 1, random from the seed and where the line is in the frame (its
// baseline, in lines of the paragraph's leading from the frame's top).
// Only the text it's applied to moves: apply it to all of a frame's text
// for the script's effect. Right to left, mirrored: toward the left edge.
export default {
  id: "humane-body",
  name: "Humane body",
  ranged: true,
  params: {
    droop: { type: "number", default: 15, min: 0, max: 45, step: 0.1, unit: "length", label: "Droop at the frame's edge" },
    shift: { type: "number", default: 5, min: 0, max: 45, step: 0.1, unit: "length", label: "Shift left or right" },
    drift: { type: "number", default: 3, min: 0, max: 30, step: 0.1, unit: "length", label: "Drift down, each line" },
    follow: { type: "boolean", default: true, label: "Letters turn with the line" },
    seed: { type: "number", default: 1, min: 0, max: 9999, step: 1, label: "Seed" },
  },

  decorate(line, ctx, params) {
    const { text, frame, style } = ctx;
    if (!frame) return [];
    const letters = line.items.filter((item, k) => k >= (line.lead ?? 0) && item.char >= 0 && !item.isSpace
      && item.kind !== "line-end" && /\S/u.test(text[item.char] ?? ""));
    const moved = letters.filter((item) => inRanges(params.ranges, item.char));
    if (moved.length === 0) return [];
    const rtl = line.direction === "rtl";
    // x from the line's start side, so right to left is the same, mirrored.
    const left = frame.x;
    const right = frame.x + frame.width;
    const along = (x) => (rtl ? right - x : x - left);
    const extent = letters.map((item) => [along(item.x), along(item.x + (item.drawnWidth ?? item.width))]).flat();
    const start = Math.min(...extent);
    const end = Math.max(...extent);
    const edge = right - left;
    // The line's place in the frame: lines of the paragraph's leading down.
    const leading = typeof style.leading === "number" ? style.leading : 1.2 * style.fontSize;
    const n = Math.max(Math.round((line.baseline - frame.y) / (leading || 1)), 0);
    const r = (min, max, salt, at = n) => rand(min, max, params.seed, at, salt);
    const extraX = r(-params.shift, params.shift, 1);
    let drift = 0;
    for (let k = 0; k <= n; k++) drift += r(-2, params.drift, 2, k);
    const droop = r(0, params.droop, 3);
    // The path: a curve from (start, 0) to (edge, droop), its first handle
    // at (end, 0), its second at its end; y down.
    const curve = (t) => {
      const u = 1 - t;
      return {
        x: u * u * u * start + 3 * u * u * t * end + (3 * t * t - 2 * t * t * t) * edge,
        y: droop * (3 * t * t - 2 * t * t * t),
        dx: -3 * u * u * start + 3 * (u * u - 2 * u * t) * end + 6 * t * u * edge,
        dy: droop * 6 * t * u,
      };
    };
    const at = (x) => {
      if (x <= start) return curve(0);
      if (x >= edge) return curve(1);
      let [low, high] = [0, 1];
      for (let k = 0; k < 30; k++) {
        const middle = (low + high) / 2;
        if (curve(middle).x < x) low = middle;
        else high = middle;
      }
      return curve((low + high) / 2);
    };
    // A letter's glyphs (a base and its marks) move together, by its middle.
    const groups = new Map();
    for (const item of moved) {
      if (!groups.has(item.char)) groups.set(item.char, []);
      groups.get(item.char).push(item);
    }
    for (const group of groups.values()) {
      const middle = group.reduce((sum, item) => sum + along(item.x + (item.drawnWidth ?? item.width) / 2), 0) / group.length;
      const point = at(middle);
      const turn = params.follow && (point.dx !== 0 || point.dy !== 0) ? (Math.atan2(point.dy, point.dx) * 180) / Math.PI : 0;
      for (const item of group) {
        const paint = item.paint ?? {};
        item.paint = {
          ...paint,
          offsetX: (paint.offsetX ?? 0) + (rtl ? -extraX : extraX),
          offsetY: (paint.offsetY ?? 0) - drift - point.y,
          ...(turn !== 0 ? { rotate: (Number(paint.rotate) || 0) + (rtl ? turn : -turn) } : {}),
        };
      }
    }
    return [];
  },
};
