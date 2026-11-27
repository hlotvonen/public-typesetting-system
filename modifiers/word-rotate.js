// Word rotate: the text it's applied to turned as one, about a point of
// it: its left end, middle or right end, on the baseline or halfway up its
// letters (their ascent to their descent), as drawn. A part of it on each
// line turns on its own, about its own point; spaces at its ends don't
// count. Nothing moves to make room: it's drawn over what's near it, as
// Character rotation is. Each glyph's own rotation (Character rotation,
// Jitter) turns with it.
export default {
  id: "word-rotate",
  name: "Word rotate",
  ranged: true,
  params: {
    angle: { type: "number", default: 15, min: -360, max: 360, step: 0.1, label: "Angle (°, counterclockwise)" },
    pivotX: {
      type: "select", default: "center", label: "Pivot",
      options: [{ value: "left", label: "Left" }, { value: "center", label: "Center" }, { value: "right", label: "Right" }],
    },
    pivotY: {
      type: "select", default: "baseline", label: "Pivot height",
      options: [{ value: "baseline", label: "Baseline" }, { value: "center", label: "Center" }],
    },
  },

  decorate(line, ctx, params) {
    const angle = Number(params.angle) || 0;
    if (angle === 0) return [];
    for (const range of params.ranges ?? [{ start: 0, end: ctx.text.length }]) {
      const items = line.items.filter((item) => item.char >= range.start && item.char < range.end);
      const inked = items.filter((item) => !item.isSpace && !/\s/u.test(ctx.text[item.char] ?? ""));
      if (inked.length === 0) continue;
      const left = Math.min(...inked.map((item) => item.x));
      const right = Math.max(...inked.map((item) => item.x + (item.drawnWidth ?? item.width)));
      const x = params.pivotX === "left" ? left : params.pivotX === "right" ? right : (left + right) / 2;
      let y = 0;
      if (params.pivotY === "center") {
        const top = Math.max(...inked.map((item) => (item.baselineShift ?? 0) + (item.ascent ?? 0)));
        const bottom = Math.min(...inked.map((item) => (item.baselineShift ?? 0) - (item.descent ?? 0)));
        y = (top + bottom) / 2;
      }
      for (const item of items) item.paint = { ...item.paint, rotateAbout: { angle, x, y } };
    }
    return [];
  },
};
