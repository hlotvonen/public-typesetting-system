import { inRanges } from "./util.js";

// Letters up and down a wave, as Godot's RichTextLabel [wave] sets them,
// still: each letter raised or lowered by where it is across the column, a
// sine of its middle's distance from the frame's left edge, so the wave
// lines up from line to line. The phase is where the wave starts, as
// Godot's time moves it. Each word may move as one, as Godot's connected
// does for joined letters; or each letter may lean with the wave. Only
// where it's drawn: the line is set as it was.
export default {
  id: "wave",
  name: "Wave",
  ranged: true,
  params: {
    amplitude: { type: "number", default: 3, min: 0, max: 48, step: 0.1, unit: "length", label: "Height" },
    wavelength: { type: "number", default: 60, min: 2, max: 1000, step: 0.1, unit: "length", label: "Wavelength" },
    phase: { type: "number", default: 0, min: -360, max: 360, step: 1, label: "Phase (°)" },
    move: {
      type: "select", default: "letter", label: "Move",
      options: [{ value: "letter", label: "Each letter" }, { value: "word", label: "Each word, as one" }],
    },
    tilt: { type: "boolean", default: false, label: "Letters lean with the wave" },
  },

  decorate(line, ctx, params) {
    if (!(params.amplitude !== 0 && params.wavelength > 0)) return [];
    const k = (2 * Math.PI) / params.wavelength;
    const phase = (params.phase * Math.PI) / 180;
    moveLetters(line, ctx, params, (x) => {
      const angle = phase + k * x;
      return {
        offsetY: params.amplitude * Math.sin(angle),
        // The wave's slope there, as an angle.
        rotate: params.tilt ? (Math.atan(params.amplitude * k * Math.cos(angle)) * 180) / Math.PI : 0,
      };
    });
    return [];
  },
};

// Each letter of the line in params.ranges (each word's, with move "word")
// moved as at(x) says, x its middle's (or its word's middle on the line)
// from the frame's left edge: { offsetX, offsetY, rotate }, added to its
// paint's.
export function moveLetters(line, ctx, params, at) {
  const { text } = ctx;
  const left = ctx.frame?.x ?? 0;
  const items = line.items.filter((item, n) => n >= (line.lead ?? 0) && item.char >= 0 && !item.isSpace
    && item.kind !== "line-end" && /\S/u.test(text[item.char] ?? "") && inRanges(params.ranges, item.char));
  const middle = (group) => {
    const x0 = Math.min(...group.map((item) => item.x));
    const x1 = Math.max(...group.map((item) => item.x + (item.drawnWidth ?? item.width)));
    return (x0 + x1) / 2 - left;
  };
  // A letter's glyphs (a base and its marks) move together.
  const groups = new Map();
  const wordOf = params.move === "word" ? wordStarts(text) : null;
  for (const item of items) {
    const key = wordOf ? wordOf(item.char) : item.char;
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(item);
  }
  for (const group of groups.values()) {
    const { offsetX = 0, offsetY = 0, rotate = 0 } = at(middle(group));
    for (const item of group) {
      const paint = item.paint ?? {};
      item.paint = {
        ...paint,
        offsetX: (paint.offsetX ?? 0) + offsetX, offsetY: (paint.offsetY ?? 0) + offsetY,
        ...(rotate !== 0 ? { rotate: (Number(paint.rotate) || 0) + rotate } : {}),
      };
    }
  }
}

// A character's word: the index its run of non-spaces starts at.
function wordStarts(text) {
  const starts = [...text.matchAll(/\S+/gu)].map((match) => match.index);
  return (char) => {
    let key = -1;
    for (const start of starts) {
      if (start > char) break;
      key = start;
    }
    return key;
  };
}
