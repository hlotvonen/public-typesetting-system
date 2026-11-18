import { lastVisible } from "./util.js";

// The first characters of a paragraph's first line and the last characters of
// its last line, shifted in opposite directions: all by the same amount, or
// ramped up to it toward the paragraph's ends.
export default {
  id: "shift-paragraph-ends",
  name: "Shift paragraph ends",

  params: {
    chars: { type: "number", default: 3, min: 1, max: 1000, step: 1, label: "Characters" },
    shift: { type: "number", default: 4, min: -1000, max: 1000, step: 0.5, unit: "length", label: "Shift" },
    ramp: { type: "boolean", default: true, label: "Ramp" },
    first: { type: "boolean", default: true, label: "First line" },
    last: { type: "boolean", default: true, label: "Last line" },
  },

  placeLine(line, ctx, params) {
    const onFirst = params.first && ctx.lineIndex === 0;
    const onLast = params.last && ctx.isLastLine;
    if (!onFirst && !onLast) return;

    // Shifts up to `chars` visible items, from `from` going by `step`. Spaces
    // between words aren't counted or shifted; an added hyphen or lineStart
    // text is, being visible glyphs. With the ramp, the outermost character
    // gets the whole shift and each one further in a step less, down to
    // shift / chars. Where the two ends meet on a one-line paragraph, an item
    // keeps the larger shift.
    const shiftFrom = (from, step, sign) => {
      let counted = 0;
      for (let i = from; i >= 0 && i < line.items.length && counted < params.chars; i += step) {
        const item = line.items[i];
        if (item.isSpace) continue;
        const amount = params.ramp ? (params.shift * (params.chars - counted)) / params.chars : params.shift;
        const shift = sign * amount;
        if (!(Math.abs(item.baselineShift ?? 0) > Math.abs(shift))) item.baselineShift = shift;
        counted++;
      }
      return counted;
    };

    const notes = [];
    // The start goes the opposite way to the end: with a positive shift the
    // paragraph comes up from below at its start and rises above at its end.
    if (onFirst) notes.push(`start ${shiftFrom(0, 1, -1)}`);
    if (onLast) notes.push(`end ${shiftFrom(lastVisible(line), -1, 1)}`);

    line.meta = {
      ...line.meta,
      tailShift: `${notes.join(", ")} × ${params.shift} pt${params.ramp ? ", ramped" : ""}`,
    };
  },
};
