import { RUN_LEADING, inRanges, leadingFor, restyle } from "./util.js";
import { noise } from "./jitter.js";

// Humane Type's Title (after Humane Type v1.5, an InDesign script by
// Beetroot design group, labs.beetrootdesign.com, CC BY 4.0): each letter
// a little off, as if set by hand: turned, skewed and
// raised or lowered, more tracking after it and a larger size, each by a
// random amount. The amounts are as the script draws them, its rand(min,
// max) a number from min up to max + 1 (so the size grows by up to a point
// more, and the skew is up to 1.1°, even at 0): turn from -turn to turn + 1
// degrees, skew 0 to 1.1, baseline from -baseline to baseline + 1 points,
// tracking 0 to tracking + 1 (1/1000 em) more, size 0 to size + 1 points
// more. Random from the seed and the letter's place in the text it's
// applied to, so they stay put while text before it is edited. Changing the
// size, tracking or baseline sets each letter on its own, without kerning
// or ligatures.
export default {
  id: "humane-title",
  name: "Humane title",
  ranged: true,
  params: {
    rotate: { type: "number", default: 3, min: 0, max: 15, step: 0.1, label: "Turn (°)" },
    baseline: { type: "number", default: 1, min: 0, max: 5, step: 0.1, unit: "length", label: "Baseline" },
    tracking: { type: "number", default: 100, min: 0, max: 300, step: 1, label: "Tracking (1/1000 em)" },
    size: { type: "number", default: 0, min: 0, max: 300, step: 0.1, unit: "size", label: "Size" },
    seed: { type: "number", default: 1, min: 0, max: 9999, step: 1, label: "Seed" },
    leading: RUN_LEADING,
  },

  styleRuns(runs, ctx, params) {
    forEachLetter(ctx.text, params, (char, place) => {
      const run = runs.find((each) => each.start <= char && char < each.end);
      if (!run) return;
      runs = restyle(runs, char, char + 1, {
        baselineShift: (run.baselineShift ?? 0) + rand(-params.baseline, params.baseline, params.seed, place, 1),
        tracking: (run.tracking ?? 0) + rand(0, params.tracking, params.seed, place, 2),
        fontSize: run.fontSize + rand(0, params.size, params.seed, place, 3),
        ...leadingFor(params),
      });
    });
    return runs;
  },

  decorate(line, ctx, params) {
    const places = new Map();
    forEachLetter(ctx.text, params, (char, place) => places.set(char, place));
    for (const item of line.items) {
      if (!places.has(item.char)) continue;
      const place = places.get(item.char);
      const paint = item.paint ?? {};
      item.paint = {
        ...paint,
        rotate: (Number(paint.rotate) || 0) + rand(-params.rotate, params.rotate, params.seed, place, 4),
        skew: (paint.skew ?? 0) + rand(0, 0.1, params.seed, place, 5),
      };
    }
    return [];
  },
};

// The script's rand(min, max): from min up to max + 1, here from the seed,
// the letter's place and a salt.
export function rand(min, max, seed, place, salt) {
  return ((noise(seed, place, salt) + 1) / 2) * (max - min + 1) + min;
}

// Each letter (character but a space) in the ranges, with its place: its
// index from its range's start.
function forEachLetter(text, params, visit) {
  for (const range of params.ranges ?? [{ start: 0, end: text.length }]) {
    for (let char = range.start; char < range.end; char++) {
      if (/\S/u.test(text[char]) && inRanges(params.ranges, char)) visit(char, char - range.start);
    }
  }
}
