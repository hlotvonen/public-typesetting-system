import { inRanges } from "./util.js";

// Letters up and down a wave, as Godot's RichTextLabel [wave] sets them,
// still: each letter raised or lowered by where it is across the column, a
// sine of its middle's distance from the frame's left edge, so the wave
// lines up from line to line. The phase is where the wave starts, as
// Godot's time moves it. Each word may move as one, as Godot's connected
// does for joined letters; or each letter may lean with the wave. Each
// wave is a sine, or a Gaussian bell up from the baseline. Normalized by a
// sine, each wave is multiplied by a half sine over its wavelength, and the
// whole by one over each span (its range's part of the line, from its
// first letter's middle to its last's), so the wave starts and ends on the
// baseline there. Fitted to each span, the waves start at its first
// letter's middle, not the frame's edge, their wavelength the nearest that
// fits a whole number of them to its last letter's. Only where it's drawn:
// the line is set as it was.
export default {
  id: "wave",
  name: "Wave",
  ranged: true,
  params: {
    amplitude: { type: "number", default: 3, min: 0, max: 48, step: 0.1, unit: "length", label: "Height" },
    wavelength: { type: "number", default: 60, min: 2, max: 1000, step: 0.1, unit: "length", label: "Wavelength" },
    phase: { type: "number", default: 0, min: -360, max: 360, step: 1, label: "Phase (°)" },
    curve: {
      type: "select", default: "sine", label: "Curve",
      options: [{ value: "sine", label: "Sine" }, { value: "bell", label: "Gaussian bell" }],
    },
    bellWidth: { type: "number", default: 17, min: 1, max: 100, step: 1, label: "Bell width (% of the wavelength)" },
    normalize: {
      type: "select", default: "none", label: "Normalize by",
      options: [{ value: "none", label: "Nothing" }, { value: "sine", label: "Sine" }],
    },
    fit: { type: "boolean", default: false, label: "Fit whole waves to each span" },
    move: {
      type: "select", default: "letter", label: "Move",
      options: [{ value: "letter", label: "Each letter" }, { value: "word", label: "Each word, as one" }],
    },
    tilt: { type: "boolean", default: false, label: "Letters lean with the wave" },
  },

  decorate(line, ctx, params) {
    if (!(params.amplitude !== 0 && params.wavelength > 0)) return [];
    moveLetters(line, ctx, params, (x, span) => {
      const y = (at) => waveAt(at, params, span);
      // The wave's slope there, as an angle.
      const slope = params.tilt ? (y(x + SLOPE_STEP) - y(x - SLOPE_STEP)) / (2 * SLOPE_STEP) : 0;
      return { offsetY: y(x), rotate: params.tilt ? (Math.atan(slope) * 180) / Math.PI : 0 };
    });
    return [];
  },
};

// Points either side of a letter's middle the wave's slope is taken over.
const SLOPE_STEP = 1e-3;

// One wave, u from 0 to 1 along it (the phase added): a sine, or a
// Gaussian bell centered in it, bellWidth its standard deviation (a
// percent of the wavelength), 1 at its top.
function waveShape(u, curve, bellWidth) {
  if (curve !== "bell") return Math.sin(2 * Math.PI * u);
  const z = (u - 0.5) / (Math.max(Number(bellWidth) || 17, 1) / 100);
  return Math.exp(-(z * z) / 2);
}

// The wave's height at x, points from the frame's left edge, in a span
// ({ from, to }, its first and last letters' middles on the line), as
// Wave's params set it.
export function waveAt(x, { amplitude, wavelength, phase = 0, curve = "sine", bellWidth = 17, normalize = "none", fit = false }, span = { from: x, to: x }) {
  const length = span.to - span.from;
  // Fitted: from the span's first middle, whole waves to its last.
  let at = x;
  let period = wavelength;
  if (fit) {
    at = x - span.from;
    if (length > 0) period = length / Math.max(Math.round(length / wavelength), 1);
  }
  const t = at / period + phase / 360;
  const u = t - Math.floor(t);
  let y = amplitude * waveShape(u, curve, bellWidth);
  if (normalize === "sine") {
    // Each wave's half sine, and the span's: 0 at its ends.
    const across = length > 0 ? Math.min(Math.max((x - span.from) / length, 0), 1) : 0;
    y *= Math.sin(Math.PI * u) * Math.sin(Math.PI * across);
  }
  return y;
}

// Each letter of the line in params.ranges (each word's, with move "word")
// moved as at(x, span) says, x its middle's (or its word's middle on the
// line) from the frame's left edge, span { from, to } the first and last of
// those middles of its range on the line: { offsetX, offsetY, rotate },
// added to its paint's.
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
  // Each range's part of the line: its first and last middles.
  const rangeOf = (char) => params.ranges?.findIndex((range) => range.start <= char && char < range.end) ?? -1;
  const spans = new Map();
  for (const group of groups.values()) {
    const key = rangeOf(group[0].char);
    const x = middle(group);
    const span = spans.get(key);
    if (span) Object.assign(span, { from: Math.min(span.from, x), to: Math.max(span.to, x) });
    else spans.set(key, { from: x, to: x });
  }
  for (const group of groups.values()) {
    const { offsetX = 0, offsetY = 0, rotate = 0 } = at(middle(group), spans.get(rangeOf(group[0].char)));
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
