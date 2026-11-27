import { extentOf, isWordSpace, stretchesIn } from "./util.js";

// Some text over or under the text it's applied to, as a chord over a
// lyric, or a gloss under each word of an interlinear translation: at its
// start, or centered on it or at its end, on the line it starts on. Each
// line's labels are in a row past its letters. Over or under, labels don't
// make room for themselves, across or between lines: give the lines the
// leading. Or beside it, as a footnote's number or a tag: left or right of
// it on the line, at the distance, on the line its end on that side is on
// (in a right-to-left paragraph, its end is on the left). There it makes
// room for itself: the word space on that side wider, or a gap between
// letters.
export default {
  id: "label",
  name: "Label",
  ranged: true,
  params: {
    text: { type: "text", default: "C", label: "Label" },
    side: {
      type: "select", default: "over", label: "Side",
      options: [
        { value: "over", label: "Over" }, { value: "under", label: "Under" },
        { value: "left", label: "Left" }, { value: "right", label: "Right" },
      ],
    },
    align: {
      type: "select", default: "start", label: "Align (over or under)",
      options: [{ value: "start", label: "At its start" }, { value: "center", label: "Centered on it" }, { value: "end", label: "At its end" }],
    },
    size: { type: "number", default: 70, min: 10, max: 200, step: 5, label: "Size (% of the text's)" },
    offset: { type: "number", default: 1, min: -12, max: 24, step: 0.5, unit: "length", label: "Distance" },
    color: { type: "color", default: "#000000", label: "Color" },
  },

  // Beside it: a gap between letters at that end, where no space is.
  gaps(ctx, params) {
    if (!beside(params) || !params.text) return [];
    return (params.ranges ?? []).map((range) => besideAt(ctx, params, range))
      .filter((at) => at > 0 && at < ctx.text.length && /\S/u.test(ctx.text[at - 1]) && /\S/u.test(ctx.text[at]));
  },

  // Beside it: room for the label in the word space or gap at that end.
  glue(space, ctx, params) {
    if (!beside(params) || !params.text || !ctx.shape || space.char < 0) return;
    const gap = space.kind === "gap";
    if (!gap && !isWordSpace(space)) return;
    let after = space.char;
    while (!gap && after < ctx.text.length && /\s/u.test(ctx.text[after])) after++;
    const at = (params.ranges ?? []).map((range) => besideAt(ctx, params, range));
    // A gap or space at the end, or the end's space before it.
    if (!at.some((end) => (gap ? space.char === end : space.char === end || after === end))) return;
    const size = (space.em ?? ctx.style.fontSize) * params.size / 100;
    const width = ctx.shape(params.text, { fontSize: size }).reduce((sum, glyph) => sum + glyph.width, 0);
    space.natural += width + Math.max(params.offset, 0);
  },

  decorate(line, ctx, params) {
    if (!params.text || !ctx.shape) return [];
    const ranges = params.ranges ?? [{ start: 0, end: ctx.text.length }];
    const lead = line.lead ?? 0;
    const letters = line.items.filter((item, k) => k >= lead && item.char >= 0 && !item.isSpace && item.kind !== "line-end");
    if (letters.length === 0) return [];
    // The row: past all the line's letters, so its labels line up.
    const row = extentOf(letters);
    const rtl = line.direction === "rtl";
    const shapes = [];
    for (const range of ranges) {
      if (beside(params)) {
        shapes.push(...besideShapes(line, ctx, params, range, rtl));
        continue;
      }
      // Its first letter, if it's on this line; its text here.
      let first = range.start;
      while (first < range.end && /\s/u.test(ctx.text[first])) first++;
      const stretches = stretchesIn(line, [range]);
      if (!stretches.some((stretch) => stretch.items.some((item) => item.char === first))) continue;
      const x0 = Math.min(...stretches.map((stretch) => stretch.x0));
      const x1 = Math.max(...stretches.map((stretch) => stretch.x1));
      const base = stretches[0].items.find((item) => item.char >= 0) ?? letters[0];
      const size = base.size * params.size / 100;
      const glyphs = ctx.shape(params.text, { font: base.font, fontSize: size });
      const width = glyphs.reduce((sum, glyph) => sum + glyph.width, 0);
      const startX = rtl ? x1 - width : x0;
      const endX = rtl ? x0 : x1 - width;
      let pen = params.align === "center" ? (x0 + x1 - width) / 2 : params.align === "end" ? endX : startX;
      const font = base.font;
      const y = params.side === "under"
        ? row.bottom - params.offset - size * (font.ascender ?? 0.8)
        : row.top + params.offset - size * (font.descender ?? -0.2);
      for (const glyph of glyphs) {
        shapes.push({
          kind: "glyph", font: glyph.font, gid: glyph.gid, size: glyph.size, variations: glyph.variations,
          x: pen + (glyph.dx ?? 0), y: y + (glyph.dy ?? 0), fill: params.color,
        });
        pen += glyph.width;
      }
    }
    return shapes;
  },
};

const beside = (params) => params.side === "left" || params.side === "right";

// Its end on the label's side: start or end, by the paragraph's direction.
function besideAt(ctx, params, range) {
  const rtl = ctx.style?.direction === "rtl";
  return (params.side === "left") !== rtl ? range.start : range.end;
}

// The label left or right of the range's part on this line, if its end on
// that side is on it, on the baseline of the letter there.
function besideShapes(line, ctx, params, range, rtl) {
  const start = (params.side === "left") !== rtl;
  // Its letter at that end.
  let char = start ? range.start : range.end - 1;
  while (char >= range.start && char < range.end && /\s/u.test(ctx.text[char])) char += start ? 1 : -1;
  if (char < range.start || char >= range.end) return [];
  const stretches = stretchesIn(line, [range]);
  if (!stretches.some((stretch) => stretch.items.some((item) => item.char === char))) return [];
  const base = stretches.flatMap((stretch) => stretch.items).find((item) => item.char === char);
  const size = base.size * params.size / 100;
  const glyphs = ctx.shape(params.text, { font: base.font, fontSize: size });
  const width = glyphs.reduce((sum, glyph) => sum + glyph.width, 0);
  let pen = params.side === "left"
    ? Math.min(...stretches.map((stretch) => stretch.x0)) - params.offset - width
    : Math.max(...stretches.map((stretch) => stretch.x1)) + params.offset;
  const y = (base.rise ?? 0) + (base.baselineShift ?? 0);
  return glyphs.map((glyph) => {
    const shape = {
      kind: "glyph", font: glyph.font, gid: glyph.gid, size: glyph.size, variations: glyph.variations,
      x: pen + (glyph.dx ?? 0), y: y + (glyph.dy ?? 0), fill: params.color,
    };
    pen += glyph.width;
    return shape;
  });
}
