// compose() result → a 2D canvas: what render.js draws as SVG, drawn on a
// canvas (an OffscreenCanvas in the demo's worker), for speed. Each glyph is
// filled from a Path2D made once per font, glyph and set of axis values.
// One point is `scale` canvas pixels. Never calls the engine.

import { underlinesOf, underlineMarks, boldened, glyphTransform, linePaints, pageSize, STROKE_JOINS, strokeBehind, tinted, variationIds } from "./render.js";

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

const shapePaths = new Map(); // path data → Path2D

function shapePathOf(d) {
  if (!shapePaths.has(d)) {
    if (shapePaths.size > 2000) shapePaths.clear();
    shapePaths.set(d, new Path2D(d));
  }
  return shapePaths.get(d);
}

// Sizes the canvas to the page at `scale` pixels a point and draws the
// lines' items on it, each character in its paint (options.paintOf, as
// render.js's). Returns the page's size in points.
export function drawCanvas(canvas, result, frame, scale, { paintOf } = {}) {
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

  // A fill or stroke color at its tint, black by default.
  const use = (color, tint) => {
    const painted = tinted(color ?? "#000", tint);
    ctx.globalAlpha = painted.opacity;
    return painted.color;
  };
  // Paint's rotateAbout (render.js's Paint), on a line whose baseline is
  // at y: the context turned about its point.
  const turnAbout = (paint, baseline) => {
    const angle = Number(paint?.rotateAbout?.angle) || 0;
    if (angle === 0) return;
    const [px, py] = [Number(paint.rotateAbout.x) || 0, baseline - (Number(paint.rotateAbout.y) || 0)];
    ctx.translate(px, py);
    ctx.rotate((-angle * Math.PI) / 180);
    ctx.translate(-px, -py);
  };
  // part: "all" of it, its "stroke" alone, or its "fill" alone (render.js's).
  const drawItem = (item, lineBaseline, paint, part = "all") => {
    const baseline = lineBaseline - (item.baselineShift ?? 0);
    if (part === "stroke" && item.kind !== "glyph") return;
    if (item.kind === "box") {
      // An anchored object: its frame, crossed, as InDesign draws an empty graphic frame.
      const [x0, y0] = [item.x, baseline - item.ascent];
      const [x1, y1] = [item.x + item.width, baseline + item.descent];
      ctx.setTransform(scale, 0, 0, scale, 0, 0);
      ctx.strokeStyle = "#000"; // a glyph's stroke may have changed it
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
      turnAbout(paint, lineBaseline);
      ctx.fillStyle = use(paint?.fill, paint?.tint);
      if (paint?.fill !== "none") ctx.fillRect(item.x, baseline - item.top, item.drawnWidth ?? item.width, item.top - item.bottom);
      ctx.globalAlpha = 1;
      return;
    }
    const path = pathOf(item.font, item.gid, item.variations);
    if (!path) return;
    paint = boldened(paint, item);
    const { scaleX, scaleY, skew, rotate, pivot, offsetX, offsetY } = glyphTransform(item, paint);
    // dx and dy: the shaper's offset from the pen, y up (marks on their base).
    const x = item.x + (item.dx ?? 0) + offsetX;
    const y = baseline - (item.dy ?? 0) - offsetY;
    // Turned with its word (rotateAbout), then skewed about the baseline,
    // the glyph's top to the right.
    ctx.setTransform(scale, 0, 0, scale, 0, 0);
    turnAbout(paint, lineBaseline);
    ctx.translate(x, y);
    if (rotate !== 0) {
      ctx.translate(pivot, 0);
      ctx.rotate((-rotate * Math.PI) / 180);
      ctx.translate(-pivot, 0);
    }
    if (skew !== 0) ctx.transform(1, 0, -Math.tan((skew * Math.PI) / 180), 1, 0, 0);
    ctx.scale(scaleX, -scaleY);
    if (paint?.fill !== "none" && part !== "stroke") {
      ctx.fillStyle = use(paint?.fill, paint?.tint);
      ctx.fill(path);
    }
    if (paint?.stroke && paint.stroke !== "none" && part !== "fill") {
      ctx.strokeStyle = use(paint.stroke, paint.strokeTint);
      ctx.lineWidth = (paint.strokeWeight ?? 1) / scaleY;
      ctx.lineJoin = STROKE_JOINS.includes(paint.strokeJoin) ? paint.strokeJoin : "miter";
      ctx.stroke(path);
      ctx.lineJoin = "miter";
    }
    ctx.globalAlpha = 1;
  };
  // A decorate hook's shape (render.js's Decoration) on a line.
  const drawShape = (shape, baseline) => {
    let path = null;
    let unit = 1; // points per unit where it's drawn, for the stroke
    if (shape.kind === "rect") {
      ctx.setTransform(scale, 0, 0, scale, 0, 0);
      path = new Path2D();
      const top = baseline - shape.y - shape.height;
      if (shape.radius > 0 && path.roundRect) path.roundRect(shape.x, top, shape.width, shape.height, shape.radius);
      else path.rect(shape.x, top, shape.width, shape.height);
    } else if (shape.kind === "path" && shape.d) {
      ctx.setTransform(scale, 0, 0, -scale, 0, scale * baseline);
      path = shapePathOf(shape.d);
    } else if (shape.kind === "glyph" && shape.font) {
      path = pathOf(shape.font, shape.gid, shape.variations);
      unit = shape.size / shape.font.upem;
      ctx.setTransform(scale, 0, 0, scale, scale * shape.x, scale * (baseline - shape.y));
      ctx.scale(unit * (shape.scaleX ?? 1), -unit);
    }
    if (!path) return;
    ctx.globalAlpha = Math.min(Math.max(shape.opacity ?? 1, 0), 1);
    if (shape.fill !== "none") {
      ctx.fillStyle = shape.fill ?? "#000";
      ctx.fill(path);
    }
    if (shape.stroke && shape.stroke !== "none") {
      ctx.strokeStyle = shape.stroke;
      ctx.lineWidth = (shape.strokeWidth ?? 1) / unit;
      ctx.stroke(path);
    }
    ctx.globalAlpha = 1;
  };
  // Shapes behind all the text first, so no line's covers another's, then
  // strokes behind all the text (render.js's Paint, strokeBehind); then
  // line by line, shapes under its text, strokes behind it, and the text.
  const allPaints = result.lines.map((line) => linePaints(line, paintOf));
  for (const line of result.lines) for (const shape of line.decorations ?? []) if (shape.layer === "back") drawShape(shape, line.baseline);
  result.lines.forEach((line, j) => line.items.forEach((item, k) => {
    if (strokeBehind(allPaints[j]?.[k]) === "all") drawItem(item, line.baseline, allPaints[j][k], "stroke");
  }));
  for (const [j, line] of result.lines.entries()) {
    const paints = allPaints[j];
    const shapes = line.decorations ?? [];
    for (const shape of shapes) if (shape.layer === "under") drawShape(shape, line.baseline);
    line.items.forEach((item, k) => { if (strokeBehind(paints?.[k]) === "line") drawItem(item, line.baseline, paints[k], "stroke"); });
    line.items.forEach((item, k) => drawItem(item, line.baseline, paints?.[k], strokeBehind(paints?.[k]) ? "fill" : "all"));
    for (const shape of shapes) if (shape.layer !== "under" && shape.layer !== "back") drawShape(shape, line.baseline);
    if (!paints) continue;
    ctx.setTransform(scale, 0, 0, scale, 0, 0);
    for (const mark of underlinesOf(line, paints).flatMap(underlineMarks)) {
      ctx.globalAlpha = mark.opacity;
      if (mark.kind === "rect") {
        ctx.fillStyle = mark.fill;
        ctx.fillRect(mark.x, mark.y, mark.width, mark.height);
        continue;
      }
      const path = new Path2D(mark.d);
      if (mark.fill && mark.fill !== "none") {
        ctx.fillStyle = mark.fill;
        ctx.fill(path);
      }
      if (mark.stroke) {
        ctx.strokeStyle = mark.stroke;
        ctx.lineWidth = mark.strokeWidth;
        ctx.stroke(path);
      }
    }
    ctx.globalAlpha = 1;
  }
  for (const item of result.items) drawItem(item, item.baseline, null);
  return size;
}
