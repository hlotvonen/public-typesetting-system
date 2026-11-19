// compose() result → SVG markup. One SVG unit is one point. Never calls the
// engine.

export const MARGIN = 24;       // around the frame
const META_WIDTH = 260;  // right margin for the meta overlay

const fontIds = new WeakMap();
let nextFontId = 0;

export function render(result, story, frame, overlayMarkup = "") {
  const { lines } = result;
  const defs = new Map();
  const marks = [];

  // Glyph items are drawn from their font's outline; box items (inline
  // images, drop caps) as an outline of their box until they get content;
  // rule items as a bar from their bottom to their top above the baseline.
  // A placeLine hook's item.baselineShift moves it up (positive) or down,
  // without changing the line.
  const drawItem = (item, lineBaseline) => {
    const baseline = lineBaseline - (item.baselineShift ?? 0);
    if (item.kind === "box") {
      // An anchored object: its frame, crossed, as InDesign draws an empty graphic frame.
      const [x0, y0] = [item.x, baseline - item.ascent];
      const [x1, y1] = [item.x + item.width, baseline + item.descent];
      marks.push(`<rect x="${n(x0)}" y="${n(y0)}" width="${n(x1 - x0)}" height="${n(y1 - y0)}" fill="none" stroke="currentColor" stroke-width="0.5"/>`
        + `<path d="M${n(x0)} ${n(y0)}L${n(x1)} ${n(y1)}M${n(x0)} ${n(y1)}L${n(x1)} ${n(y0)}" stroke="currentColor" stroke-width="0.25"/>`);
      return;
    }
    if (item.kind === "rule") {
      // A bar: Devanagari's headline across a gap the line stretched.
      marks.push(`<rect x="${n(item.x)}" y="${n(baseline - item.top)}" width="${n(item.drawnWidth ?? item.width)}" height="${n(item.top - item.bottom)}"/>`);
      return;
    }
    // Each set of axis values (a width-axis instance) gets its own paths.
    const path = item.font.glyphPath(item.gid, item.variations);
    if (!path) return;
    const instance = variationIds(item.variations);
    const id = `f${idOf(item.font)}g${item.gid}${instance}`;
    if (!defs.has(id)) defs.set(id, `<path id="${id}" d="${path}"/>`);
    const scale = item.size / item.font.upem;
    const scaleX = scale * (item.scaleX ?? 1);
    // dx and dy: the shaper's offset from the pen, y up (marks on their base).
    const x = item.x + (item.dx ?? 0);
    const y = baseline - (item.dy ?? 0);
    marks.push(`<use href="#${id}" transform="translate(${n(x)} ${n(y)}) scale(${n4(scaleX)} ${n4(-scale)})"/>`);
  };
  for (const line of lines) {
    for (const item of line.items) drawItem(item, line.baseline);
  }
  for (const item of result.items) drawItem(item, item.baseline);

  const { width, height } = pageSize(result, frame);
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${n(width)}pt" height="${n(height)}pt" viewBox="0 0 ${n(width)} ${n(height)}">`
    + `<defs>${[...defs.values()].join("")}</defs>`
    + `<g id="text">${marks.join("")}</g>`
    + overlayMarkup
    + `</svg>`;
}

// The page's size in points: the frame with its margin, room for the meta
// overlay on the right, and as far down as the lines go.
export function pageSize({ lines }, frame) {
  const bottom = lines.reduce((max, line) => Math.max(max, line.baseline + line.descent), frame.y + frame.height);
  return { width: frame.x + frame.width + META_WIDTH, height: bottom + MARGIN * 2 };
}

export function n(value) {
  return Math.round(value * 100) / 100;
}

function n4(value) {
  return Math.round(value * 1e6) / 1e6;
}

// A suffix for path ids that tells instances apart, e.g. "v80.5" for wdth
// 80.5; "" at the font's defaults. Values are rounded to 0.1.
export function variationIds(variations) {
  if (!variations) return "";
  return Object.keys(variations).sort()
    .map((tag) => `-${tag}${Math.round(variations[tag] * 10) / 10}`.replace(/\./g, "_"))
    .join("");
}

function idOf(font) {
  if (!fontIds.has(font)) fontIds.set(font, nextFontId++);
  return fontIds.get(font);
}
