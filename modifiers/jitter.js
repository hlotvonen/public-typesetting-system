import { RUN_LEADING, inRanges, leadingFor, restyle } from "./util.js";

// Letters a little off: each turned, raised or lowered, and larger or
// smaller, by a random amount up to the most given, for a handwritten or
// ransom-note look. The amounts are the seed's and the letter's place in
// the text it's applied to, so they stay put while text before it is
// edited. Changing the size or baseline sets each letter on its own,
// without kerning or ligatures.
export default {
  id: "jitter",
  name: "Jitter",
  ranged: true,
  params: {
    rotate: { type: "number", default: 6, min: 0, max: 45, step: 0.1, label: "Turn (degrees, at most)" },
    baseline: { type: "number", default: 0, min: 0, max: 12, step: 0.1, unit: "length", label: "Baseline (at most)" },
    size: { type: "number", default: 0, min: 0, max: 50, step: 0.1, label: "Size (% at most)" },
    seed: { type: "number", default: 1, min: 0, max: 9999, step: 1, label: "Seed" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    if (!(params.baseline > 0) && !(params.size > 0)) return runs;
    forEachLetter(ctx.text, params, (char, place) => {
      const run = runs.find((each) => each.start <= char && char < each.end);
      if (!run) return;
      const attributes = {};
      if (params.baseline > 0) attributes.baselineShift = (run.baselineShift ?? 0) + params.baseline * noise(params.seed, place, 1);
      if (params.size > 0) {
        attributes.fontSize = run.fontSize * (1 + (params.size / 100) * noise(params.seed, place, 2));
        Object.assign(attributes, leadingFor(params));
      }
      runs = restyle(runs, char, char + 1, attributes);
    });
    return runs;
  },

  decorate(line, ctx, params) {
    if (!(params.rotate > 0)) return [];
    const places = new Map();
    forEachLetter(ctx.text, params, (char, place) => places.set(char, place));
    for (const item of line.items) {
      if (!places.has(item.char)) continue;
      item.paint = { ...item.paint, rotate: params.rotate * noise(params.seed, places.get(item.char), 3) };
    }
    return [];
  },
};

// Each letter (character but a space) in the ranges, with its place: its
// index from its range's start.
function forEachLetter(text, params, visit) {
  for (const range of params.ranges ?? [{ start: 0, end: text.length }]) {
    for (let char = range.start; char < range.end; char++) {
      if (/\S/u.test(text[char]) && inRanges(params.ranges, char)) visit(char, char - range.start);
    }
  }
}

// A number from -1 to 1, the same for the same seed, place and salt.
export function noise(seed, place, salt) {
  let h = Math.imul((seed | 0) + 0x632be5ab, 0x9e3779b1) ^ Math.imul(place + 1, 0x85ebca6b) ^ Math.imul(salt, 0xc2b2ae35);
  h ^= h >>> 16;
  h = Math.imul(h, 0x7feb352d);
  h ^= h >>> 15;
  h = Math.imul(h, 0x846ca68b);
  h ^= h >>> 16;
  return ((h >>> 0) / 4294967295) * 2 - 1;
}
