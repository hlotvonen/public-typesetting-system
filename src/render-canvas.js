// compose() result → a 2D canvas: what render.js draws as SVG, drawn on a
// canvas (an OffscreenCanvas in the demo's worker), for speed. Each glyph is
// filled from a Path2D made once per font, glyph and set of axis values.
// One point is `scale` canvas pixels. Never calls the engine.

import { pageSize, variationIds } from "./render.js";

const paths = new WeakMap(); // font → Map(glyph and axis values → Path2D or null)

function pathOf(font, gid, variations) {
  if (!paths.has(font)) paths.set(font, new Map());
  const cache = paths.get(font);
  const key = `${gid}${variationIds(variations)}`;
  if (!cache.has(key)) {
    const d = font.glyphPath(gid, variations);
    cache.set(key, d ? new Path2D(d) : null);
  }
  return cache.get(key);
}

// Sizes the canvas to the page at `scale` pixels a point and draws the
// lines' items on it. Returns the page's size in points.
export function drawCanvas(canvas, result, frame, scale) {
  const size = pageSize(result, frame);
  const width = Math.ceil(size.width * scale);
  const height = Math.ceil(size.height * scale);
  if (canvas.width !== width) canvas.width = width;
  if (canvas.height !== height) canvas.height = height;
  const ctx = canvas.getContext("2d");
  ctx.setTransform(1, 0, 0, 1, 0, 0);
  ctx.clearRect(0, 0, width, height);
  ctx.fillStyle = "#000";
  ctx.strokeStyle = "#000";

  const drawItem = (item, lineBaseline) => {
    const baseline = lineBaseline - (item.baselineShift ?? 0);
    if (item.kind === "box") {
      // An anchored object: its frame, crossed, as InDesign draws an empty graphic frame.
      const [x0, y0] = [item.x, baseline - item.ascent];
      const [x1, y1] = [item.x + item.width, baseline + item.descent];
      ctx.setTransform(scale, 0, 0, scale, 0, 0);
      ctx.lineWidth = 0.5;
      ctx.strokeRect(x0, y0, x1 - x0, y1 - y0);
      ctx.lineWidth = 0.25;
      ctx.beginPath();
      ctx.moveTo(x0, y0);
      ctx.lineTo(x1, y1);
      ctx.moveTo(x0, y1);
      ctx.lineTo(x1, y0);
      ctx.stroke();
      return;
    }
    if (item.kind === "rule") {
      // A bar: Devanagari's headline across a gap the line stretched.
      ctx.setTransform(scale, 0, 0, scale, 0, 0);
      ctx.fillRect(item.x, baseline - item.top, item.drawnWidth ?? item.width, item.top - item.bottom);
      return;
    }
    const path = pathOf(item.font, item.gid, item.variations);
    if (!path) return;
    const unit = item.size / item.font.upem;
    // dx and dy: the shaper's offset from the pen, y up (marks on their base).
    const x = item.x + (item.dx ?? 0);
    const y = baseline - (item.dy ?? 0);
    ctx.setTransform(scale * unit * (item.scaleX ?? 1), 0, 0, -scale * unit, scale * x, scale * y);
    ctx.fill(path);
  };
  for (const line of result.lines) {
    for (const item of line.items) drawItem(item, line.baseline);
  }
  for (const item of result.items) drawItem(item, item.baseline);
  return size;
}
