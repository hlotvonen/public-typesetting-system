// compose() result → SVG markup. One SVG unit is one point. Never calls the
// engine.

export const MARGIN = 24;       // around the frame
const META_WIDTH = 260;  // right margin for the meta overlay

const fontIds = new WeakMap();
let nextFontId = 0;

// options.metaMargin: false leaves out the room on the right for the meta
// overlay, for a page drawn without overlays: the frame then has MARGIN on
// its right, as on its left in the demo.
// options.paintOf(paragraph, char) → Paint | null: how each character is
// drawn (Paint, below), by its paragraph's index in the story and its index
// in the paragraph's text; null, or no paintOf, draws it plain, in black.
export function render(result, story, frame, overlayMarkup = "", { paintOf, metaMargin = true } = {}) {
  const { lines } = result;
  const defs = new Map();
  const marks = [];

  // Glyph items are drawn from their font's outline; box items (inline
  // images, drop caps) as an outline of their box until they get content;
  // rule items as a bar from their bottom to their top above the baseline.
  // A placeLine hook's item.baselineShift moves it up (positive) or down,
  // without changing the line.
  // part: "all" of it, its "stroke" alone, or its "fill" alone (a stroke
  // behind the type, Paint's strokeBehind, drawn apart).
  const drawItem = (item, lineBaseline, paint, part = "all") => {
    const baseline = lineBaseline - (item.baselineShift ?? 0);
    const turned = turnedAbout(paint, lineBaseline);
    if (part === "stroke" && item.kind !== "glyph") return;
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
      marks.push(`<rect x="${n(item.x)}" y="${n(baseline - item.top)}" width="${n(item.drawnWidth ?? item.width)}" height="${n(item.top - item.bottom)}"${turned ? ` transform="${turned}"` : ""}${svgPaint(paint, 1, part)}/>`);
      return;
    }
    // Each set of axis values (a width-axis instance) gets its own paths.
    const path = item.font.glyphPath(item.gid, item.variations);
    if (!path) return;
    paint = boldened(paint, item);
    const instance = variationIds(item.variations);
    const id = glyphId(item, path, instance);
    const { scaleX, scaleY, skew, rotate, pivot, offsetX, offsetY } = glyphTransform(item, paint);
    // dx and dy: the shaper's offset from the pen, y up (marks on their base).
    const x = item.x + (item.dx ?? 0) + offsetX;
    const y = baseline - (item.dy ?? 0) - offsetY;
    const rotated = rotate !== 0 ? ` rotate(${n4(-rotate)} ${n4(pivot)} 0)` : "";
    const skewed = skew !== 0 ? ` skewX(${n4(-skew)})` : "";
    marks.push(`<use href="#${id}" transform="${turned ? `${turned} ` : ""}translate(${n(x)} ${n(y)})${rotated}${skewed} scale(${n4(scaleX)} ${n4(-scaleY)})"${svgPaint(paint, item.size / item.font.upem, part)}/>`);
  };
  // A glyph's path, in defs once for each font, glyph and axis values.
  const glyphId = (item, path, instance) => {
    const id = `f${idOf(item.font)}g${item.gid}${instance}`;
    if (!defs.has(id)) defs.set(id, `<path id="${id}" d="${path}"/>`);
    return id;
  };
  // A decorate hook's shape (Decoration, below) on a line.
  const drawShape = (shape, baseline) => {
    const paint = shapePaint(shape);
    if (shape.kind === "rect") {
      const radius = shape.radius > 0 ? ` rx="${n(shape.radius)}"` : "";
      marks.push(`<rect x="${n(shape.x)}" y="${n(baseline - shape.y - shape.height)}" width="${n(shape.width)}" height="${n(shape.height)}"${radius}${paint}/>`);
    } else if (shape.kind === "path" && shape.d) {
      marks.push(`<path d="${shape.d}" transform="matrix(1 0 0 -1 0 ${n(baseline)})"${paint}/>`);
    } else if (shape.kind === "glyph" && shape.font) {
      const path = shape.font.glyphPath(shape.gid, shape.variations);
      if (!path) return;
      const id = glyphId(shape, path, variationIds(shape.variations));
      const scale = shape.size / shape.font.upem;
      marks.push(`<use href="#${id}" transform="translate(${n(shape.x)} ${n(baseline - shape.y)}) scale(${n4(scale * (shape.scaleX ?? 1))} ${n4(-scale)})"${shapePaint(shape, scale)}/>`);
    }
  };
  // Shapes behind all the text first, so no line's covers another's, then
  // strokes behind all the text (Paint's strokeBehind); then line by line,
  // shapes under its text, strokes behind it, and the text.
  const allPaints = lines.map((line) => linePaints(line, paintOf));
  for (const line of lines) for (const shape of line.decorations ?? []) if (shape.layer === "back") drawShape(shape, line.baseline);
  lines.forEach((line, j) => line.items.forEach((item, k) => {
    if (strokeBehind(allPaints[j]?.[k]) === "all") drawItem(item, line.baseline, allPaints[j][k], "stroke");
  }));
  lines.forEach((line, j) => {
    const paints = allPaints[j];
    const shapes = line.decorations ?? [];
    for (const shape of shapes) if (shape.layer === "under") drawShape(shape, line.baseline);
    line.items.forEach((item, k) => { if (strokeBehind(paints?.[k]) === "line") drawItem(item, line.baseline, paints[k], "stroke"); });
    line.items.forEach((item, k) => drawItem(item, line.baseline, paints?.[k], strokeBehind(paints?.[k]) ? "fill" : "all"));
    for (const shape of shapes) if (shape.layer !== "under" && shape.layer !== "back") drawShape(shape, line.baseline);
    for (const mark of paints ? underlinesOf(line, paints).flatMap(underlineMarks) : []) {
      const alpha = mark.opacity < 1 ? ` opacity="${n(mark.opacity)}"` : "";
      if (mark.kind === "rect") marks.push(`<rect x="${n(mark.x)}" y="${n(mark.y)}" width="${n(mark.width)}" height="${n4(mark.height)}" fill="${mark.fill}"${alpha}/>`);
      else marks.push(`<path d="${mark.d}" fill="${mark.fill ?? "none"}"${mark.stroke ? ` stroke="${mark.stroke}" stroke-width="${n4(mark.strokeWidth)}"` : ""}${alpha}/>`);
    }
  });
  for (const item of result.items) drawItem(item, item.baseline, null);

  const { width, height } = pageSize(result, frame, { metaMargin });
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${n(width)}pt" height="${n(height)}pt" viewBox="0 0 ${n(width)} ${n(height)}">`
    + `<defs>${[...defs.values()].join("")}</defs>`
    + `<g id="text">${marks.join("")}</g>`
    + overlayMarkup
    + `</svg>`;
}

// Paint: how characters are drawn, the renderer's alone, from a paintOf
// the renderer is given; compose never sees it. All optional:
//   fill             a CSS color, or "none"; default black
//   tint             the fill's, a fraction: 1 full, 0 paper white
//   stroke           a CSS color around each glyph's outline, on its middle
//   strokeWeight     points; default 1
//   strokeTint       the stroke's, as tint
//   strokeJoin       the stroke's corners: "round", "bevel", else sharp (miter)
//   strokeBehind     "line": the stroke behind its line's type, drawn before
//                    any of the line's glyphs, so it only goes out from the
//                    letters; "all": behind all the type, every line's
//                    before any line's glyphs (and over shapes in layer
//                    "back"); else over its fill, the default
//   underline        true, or { offset, weight, color, tint, style, gap,
//   strikethrough    skipInk }: offset points below the baseline to the
//                    line's middle (above, for strikethrough), weight its
//                    thickness, both by default the font's (Font underline
//                    and strikeout, at the glyph's size); color and tint by
//                    default the fill's; style "solid" (the default),
//                    "dashed", "dotted", "double" or "wavy"; gap, a CSS
//                    color between its dashes, dots or two lines; skipInk,
//                    an underline broken where glyphs' ink crosses it
//                    (descenders), as far as its thickness and a half off
//   fauxBold         true: each glyph stroked in its fill's color, as thick
//                    as FAUX_BOLD of its size, unless it has a stroke
//   skew             degrees, a glyph's top leaning right; InDesign's Skew
//   verticalScale    a fraction of each glyph's height, from its baseline;
//                    the line's height doesn't change
//   rotate           degrees, counterclockwise, about the middle of the
//                    glyph's advance on its baseline; InDesign's Character
//                    Rotation
//   rotateAbout      { angle, x, y }: the glyph (or rule) turned angle
//                    degrees counterclockwise about a point of its line, x
//                    as items' are, y points up from the line's baseline,
//                    after all else, so the glyphs given one turn as one
//                    (Word rotate)
//   offsetX, offsetY points the glyph is drawn moved, right and up, where
//                    it's set unchanged (Wave, Tornado)

// Decoration: a shape a decorate hook draws with a line (line.decorations),
// x as its items' are, on the page, y points up from its baseline, so it
// moves with the line:
//   { kind: "rect", x, y, width, height, radius }   y its bottom; radius optional
//   { kind: "path", d }                              SVG path data, y up
//   { kind: "glyph", font, gid, size, x, y, variations, scaleX } a glyph, y its baseline
// and how it's drawn, all optional:
//   fill             a CSS color, or "none"; default black
//   stroke           a CSS color around it, on its middle
//   strokeWidth      points; default 1
//   opacity          0 to 1, of all of it; default 1
//   layer            "under" the line's text, "back" behind all the text (all lines'
//                    back shapes drawn first, so one never covers another line's
//                    letters), or "over" it (the default)

// A shape's fill, stroke and opacity as SVG attributes; unit as svgPaint's.
function shapePaint(shape, unit = 1) {
  let out = ` fill="${shape.fill ?? "#000"}"`;
  if (shape.stroke && shape.stroke !== "none") out += ` stroke="${shape.stroke}" stroke-width="${n4((shape.strokeWidth ?? 1) / unit)}"`;
  if (shape.opacity !== undefined && shape.opacity < 1) out += ` opacity="${n(Math.max(shape.opacity, 0))}"`;
  return out;
}

// Each of a line's items' paint, by its paragraph and char; an item with no
// char of the text (a hyphen, a list marker) takes the paint of the text's
// item before it, or at the line's start the one after; and over it, the
// one a decorate hook set on the item (item.paint), an item with no char
// that one's too, so a hyphen moves and turns with the letter before it.
// Null without either.
export function linePaints(line, paintOf) {
  const set = line.items.some((item) => item.paint);
  if (!paintOf && !set) return null;
  const paints = line.items.map((item) => (item.char >= 0 ? paintOf?.(line.paragraph, item.char) ?? null : undefined));
  let last;
  paints.forEach((paint, k) => {
    if (paint === undefined) paints[k] = last;
    else last = paint;
  });
  let next = null;
  for (let k = paints.length - 1; k >= 0; k--) {
    if (paints[k] === undefined) paints[k] = next;
    else next = paints[k];
  }
  if (set) {
    // Each item's own, or its neighbor's that its text's paint came from.
    const own = line.items.map((item) => (item.char >= 0 ? item.paint ?? null : undefined));
    let before;
    own.forEach((paint, k) => {
      if (paint === undefined) own[k] = line.items[k].paint ?? before;
      else before = paint;
    });
    let after = null;
    for (let k = own.length - 1; k >= 0; k--) {
      if (own[k] === undefined) own[k] = after;
      else if (line.items[k].char >= 0) after = own[k];
    }
    own.forEach((paint, k) => {
      if (paint) paints[k] = { ...paints[k], ...paint };
    });
  }
  return paints;
}

// A glyph's scales, font units to points, its skew in degrees, its
// rotation: degrees counterclockwise about pivot, points right of its
// origin (the middle of its advance), and its offset (paint's offsetX and
// offsetY), points right and up.
export function glyphTransform(item, paint) {
  const scale = item.size / item.font.upem;
  const rotate = Number(paint?.rotate) || 0;
  return {
    scaleX: scale * (item.scaleX ?? 1), scaleY: scale * (paint?.verticalScale ?? 1), skew: paint?.skew ?? 0,
    rotate, pivot: (item.drawnWidth ?? item.width) / 2 - (item.dx ?? 0),
    offsetX: Number(paint?.offsetX) || 0, offsetY: Number(paint?.offsetY) || 0,
  };
}

// Paint's rotateAbout as an SVG transform, on a line whose baseline is at
// y: "" if it has none.
function turnedAbout(paint, baseline) {
  const about = paint?.rotateAbout;
  const angle = Number(about?.angle) || 0;
  if (angle === 0) return "";
  return `rotate(${n4(-angle)} ${n4(Number(about.x) || 0)} ${n4(baseline - (Number(about.y) || 0))})`;
}

// A color at a tint: { color, opacity }. A hex or rgb() color is mixed with
// white, as a tint prints on paper; another (a name, hsl()) is drawn at the
// tint's opacity instead.
export function tinted(color, tint = 1) {
  const t = Math.min(Math.max(Number.isFinite(tint) ? tint : 1, 0), 1);
  if (t === 1 || color === "none") return { color, opacity: 1 };
  const rgb = rgbOf(color);
  if (!rgb) return { color, opacity: t };
  const mix = rgb.map((c) => Math.round(255 - (255 - c) * t));
  return { color: `rgb(${mix.join(",")})`, opacity: 1 };
}

function rgbOf(color) {
  const hex = /^#([\da-f]{3}|[\da-f]{6})$/i.exec(String(color).trim());
  if (hex) {
    const digits = hex[1].length === 3 ? [...hex[1]].map((d) => d + d) : hex[1].match(/../g);
    return digits.map((d) => parseInt(d, 16));
  }
  const rgb = /^rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)$/i.exec(String(color).trim());
  return rgb ? rgb.slice(1, 4).map(Number) : null;
}

// A stroke's corners other than sharp (miter, the default): Paint's strokeJoin.
export const STROKE_JOINS = ["round", "bevel"];

// Where a glyph's stroke is drawn (Paint's strokeBehind): "line", "all", or
// null over its fill (or for no stroke).
export function strokeBehind(paint) {
  if (!paint?.stroke || paint.stroke === "none") return null;
  return paint.strokeBehind === "line" || paint.strokeBehind === "all" ? paint.strokeBehind : null;
}

// The fill and stroke of a glyph or rule as SVG attributes; unit is points
// per unit where it's drawn (font units, for a glyph), for the stroke's
// width; part, "all", or its "stroke" or "fill" alone (drawItem's).
function svgPaint(paint, unit, part = "all") {
  if (!paint) return "";
  if (part === "fill") paint = { ...paint, stroke: undefined };
  let out = part === "stroke" ? ` fill="none"` : "";
  if (part !== "stroke" && (paint.fill !== undefined || paint.tint !== undefined)) {
    const { color, opacity } = tinted(paint.fill ?? "#000", paint.tint);
    out += ` fill="${color}"${opacity < 1 ? ` fill-opacity="${n(opacity)}"` : ""}`;
  }
  if (paint.stroke && paint.stroke !== "none") {
    const { color, opacity } = tinted(paint.stroke, paint.strokeTint);
    out += ` stroke="${color}" stroke-width="${n4((paint.strokeWeight ?? 1) / unit)}"${opacity < 1 ? ` stroke-opacity="${n(opacity)}"` : ""}`;
    if (STROKE_JOINS.includes(paint.strokeJoin)) out += ` stroke-linejoin="${paint.strokeJoin}"`;
  }
  return out;
}

// A line's underlines and strikethroughs (Paint): one segment over each
// stretch of consecutive items, left to right, drawn alike (the same
// settings, font, size and rise), its trailing spaces left out. Each is
// { x0, x1, y, thickness, color, opacity }, y the middle of the line.
export function underlinesOf(line, paints) {
  const { items } = line;
  let visibleEnd = items.length;
  while (visibleEnd > 0 && (items[visibleEnd - 1].isSpace || items[visibleEnd - 1].kind === "line-end")) visibleEnd--;
  const order = items.map((item, k) => k).filter((k) => k < visibleEnd || k >= line.items.length - (line.tail ?? 0))
    .filter((k) => items[k].kind !== "line-end" && items[k].kind !== "box")
    .sort((a, b) => items[a].x - items[b].x);
  const out = [];
  for (const kind of ["underline", "strikethrough"]) {
    let open = null;
    for (const k of order) {
      const item = items[k];
      const given = paints[k]?.[kind];
      const key = given ? `${JSON.stringify(given)}|${item.font?.upem}|${item.size}|${item.rise ?? 0}|${item.baselineShift ?? 0}` : null;
      const x1 = item.x + (item.drawnWidth ?? item.width);
      if (key !== null && open?.key === key) {
        open.x1 = Math.max(open.x1, x1);
        open.items.push(item);
        continue;
      }
      if (open) out.push(...skippingInk(open, line.baseline));
      open = key === null ? null : { key, ...decoration(kind, given, item, paints[k], line.baseline), x0: item.x, x1, items: [item] };
    }
    if (open) out.push(...skippingInk(open, line.baseline));
  }
  return out.map(({ key, items, skipInk, ...segment }) => segment);
}

// An underline segment, or with skipInk its pieces between where its
// items' glyphs' ink crosses it (Font inkAcross), each as far as the
// line's thickness and a half off; a piece shorter than its thickness left
// out.
function skippingInk(segment, lineBaseline) {
  if (!segment.skipInk) return [segment];
  const holes = [];
  const pad = segment.thickness * 1.5;
  for (const item of segment.items) {
    if (!item.font?.inkAcross || item.gid === undefined) continue;
    const scale = item.size / item.font.upem;
    const baseline = lineBaseline - (item.baselineShift ?? 0) - (item.dy ?? 0);
    const bottom = (baseline - segment.y - segment.thickness) / scale;
    const top = (baseline - segment.y + segment.thickness) / scale;
    const across = scale * (item.scaleX ?? 1);
    for (const [left, right] of item.font.inkAcross(item.gid, bottom, top, item.variations)) {
      const x = item.x + (item.dx ?? 0);
      holes.push([x + left * across - pad, x + right * across + pad]);
    }
  }
  holes.sort((a, b) => a[0] - b[0]);
  const pieces = [];
  let from = segment.x0;
  for (const [a, b] of holes) {
    if (a > from) pieces.push([from, Math.min(a, segment.x1)]);
    from = Math.max(from, b);
    if (from >= segment.x1) break;
  }
  if (from < segment.x1) pieces.push([from, segment.x1]);
  return pieces.filter(([a, b]) => b - a >= segment.thickness).map(([x0, x1]) => ({ ...segment, x0, x1 }));
}

// What an underline or strikethrough segment is drawn with, by its style:
// rectangles ({ kind: "rect", x, y, width, height, fill, opacity }) and
// paths ({ kind: "path", d, fill, stroke, strokeWidth, opacity }), on the
// page, y down.
export function underlineMarks({ x0, x1, y, thickness: t, color, opacity, style = "solid", gap }) {
  const width = x1 - x0;
  const rect = (x, top, w, h, fill = color) => ({ kind: "rect", x, y: top, width: w, height: h, fill, opacity });
  const f = (v) => Math.round(v * 1000) / 1000;
  const behind = gap && gap !== "none" ? [rect(x0, y - t / 2, width, t, gap)] : [];
  if (style === "double") {
    return [...(behind.length ? [rect(x0, y - t / 2, width, t, gap)] : []), rect(x0, y - 1.5 * t, width, t), rect(x0, y + 0.5 * t, width, t)];
  }
  if (style === "dashed") {
    const [dash, space] = [Math.max(3 * t, 1), Math.max(1.5 * t, 0.5)];
    const out = [...behind];
    for (let x = x0; x < x1 - 1e-9; x += dash + space) out.push(rect(x, y - t / 2, Math.min(dash, x1 - x), t));
    return out;
  }
  if (style === "dotted") {
    const r = t / 2;
    const step = Math.max(2 * t, 0.5);
    let d = "";
    for (let cx = x0 + r; cx <= x1 - r + 1e-9; cx += step) d += `M${f(cx - r)} ${f(y)}a${f(r)} ${f(r)} 0 1 0 ${f(2 * r)} 0a${f(r)} ${f(r)} 0 1 0 ${f(-2 * r)} 0Z`;
    return [...behind, { kind: "path", d, fill: color, opacity }];
  }
  if (style === "wavy") {
    const length = Math.max(4 * t, 2);
    let d = `M${f(x0)} ${f(y)}`;
    for (let x = x0, up = true; x < x1 - 1e-9; x += length / 2, up = !up) {
      const to = Math.min(x + length / 2, x1);
      d += `Q${f((x + to) / 2)} ${f(y + (up ? -t : t) * ((to - x) / (length / 2)))} ${f(to)} ${f(y)}`;
    }
    return [{ kind: "path", d, fill: "none", stroke: color, strokeWidth: t, opacity }];
  }
  return [rect(x0, y - t / 2, width, t)];
}

// Faux bold's stroke: a fraction of the glyph's size.
export const FAUX_BOLD = 0.03;

// A glyph's paint with fauxBold made a stroke in its fill's color.
export function boldened(paint, item) {
  if (!paint?.fauxBold || (paint.stroke && paint.stroke !== "none") || paint.fill === "none") return paint;
  return { ...paint, stroke: paint.fill ?? "#000", strokeTint: paint.tint, strokeWeight: item.size * FAUX_BOLD };
}

// Where an item's underline or strikethrough goes, how thick, in what color.
function decoration(kind, given, item, paint, lineBaseline) {
  const settings = given === true ? {} : given;
  const metrics = (kind === "underline" ? item.font?.underline : item.font?.strikeout)
    ?? (kind === "underline" ? { position: -0.075, thickness: 0.05 } : { position: 0.3, thickness: 0.05 });
  const thickness = settings.weight ?? metrics.thickness * item.size;
  // The font's position is its line's top; offset is to its middle.
  const fromFont = (metrics.position - metrics.thickness / 2) * item.size;
  const up = settings.offset !== undefined ? (kind === "underline" ? -settings.offset : settings.offset) : fromFont;
  const baseline = lineBaseline - (item.baselineShift ?? 0) - (item.rise ?? 0);
  const fill = paint?.fill && paint.fill !== "none" ? paint.fill : paint?.stroke ?? "#000";
  const { color, opacity } = tinted(settings.color ?? fill, settings.tint ?? (settings.color ? 1 : paint?.tint));
  const style = ["dashed", "dotted", "double", "wavy"].includes(settings.style) ? settings.style : "solid";
  return {
    y: baseline - up, thickness, color, opacity, style,
    ...(settings.gap && settings.gap !== "none" ? { gap: settings.gap } : {}),
    ...(kind === "underline" && settings.skipInk ? { skipInk: true } : {}),
  };
}

// The page's size in points: the frame with its margin, room for the meta
// overlay on the right (or, without metaMargin, MARGIN), and as far down as
// the lines go.
export function pageSize({ lines }, frame, { metaMargin = true } = {}) {
  const bottom = lines.reduce((max, line) => Math.max(max, line.baseline + line.descent), frame.y + frame.height);
  return { width: frame.x + frame.width + (metaMargin ? META_WIDTH : MARGIN), height: bottom + MARGIN * 2 };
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
