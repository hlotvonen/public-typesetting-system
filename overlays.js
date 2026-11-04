// Debug overlays: one SVG group per overlay, drawn on top of the text.

import { n } from "./render.js";

export const OVERLAYS = [
  { id: "frame", label: "Frame", draw: drawFrame, enabled: true },
  { id: "wrap", label: "Wrap objects", draw: drawWraps, enabled: true },
  { id: "spans", label: "Spans", draw: drawSpans, enabled: false },
  { id: "baselines", label: "Baselines", draw: drawBaselines, enabled: true },
  { id: "breaks", label: "Break candidates", draw: drawBreaks, enabled: false },
  { id: "slack", label: "Slack", draw: drawSlack, enabled: false },
  { id: "zone", label: "Tolerance zone", draw: drawZones, enabled: false },
  { id: "meta", label: "Meta", draw: drawMeta, enabled: true },
  { id: "pins", label: "Pins", draw: drawPins, enabled: false },
];

// result: what compose() returned. enabled: Set of overlay ids.
export function overlays(result, story, frame, enabled) {
  return OVERLAYS
    .filter((overlay) => enabled.has(overlay.id))
    .map((overlay) => `<g id="overlay-${overlay.id}">${overlay.draw(result.lines, story, frame)}</g>`)
    .join("");
}

// Each wrap object, filled, and its offset as a dashed outline of the area
// the text keeps clear of (approximately: the shape grown by the offset).
function drawWraps(lines, story, frame) {
  return (frame.wraps ?? []).map(({ points, offset = 0 }) => {
    const d = (pts) => `M${pts.map(([x, y]) => `${n(x)} ${n(y)}`).join("L")}Z`;
    const shape = `<path d="${d(points)}" fill="#999" fill-opacity="0.25" stroke="#999" stroke-width="0.5"/>`;
    if (!(offset > 0)) return shape;
    const xs = points.map(([x]) => x);
    const ys = points.map(([, y]) => y);
    const cx = (Math.min(...xs) + Math.max(...xs)) / 2;
    const cy = (Math.min(...ys) + Math.max(...ys)) / 2;
    const grown = points.map(([x, y]) => {
      const length = Math.hypot(x - cx, y - cy) || 1;
      return [x + ((x - cx) / length) * offset, y + ((y - cy) / length) * offset];
    });
    return `${shape}<path d="${d(grown)}" fill="none" stroke="#999" stroke-width="0.5" stroke-dasharray="2 1.5"/>`;
  }).join("");
}

function drawFrame(lines, story, frame) {
  return `<rect x="${n(frame.x)}" y="${n(frame.y)}" width="${n(frame.width)}" height="${n(frame.height)}" fill="none" stroke="#888" stroke-width="0.5"/>`;
}

// The space asked for each line: from the top of the line, one of its leadings tall.
function drawSpans(lines) {
  return lines.map((line) => {
    const { leading } = line;
    const top = line.baseline - line.ascent;
    return `<rect x="${n(line.span.x0)}" y="${n(top)}" width="${n(line.span.x1 - line.span.x0)}" height="${n(leading)}" fill="#08f" fill-opacity="0.08" stroke="#08f" stroke-width="0.25"/>`;
  }).join("");
}

function drawBaselines(lines, story, frame) {
  return lines.map((line) =>
    `<line x1="${n(frame.x)}" x2="${n(frame.x + frame.width)}" y1="${n(line.baseline)}" y2="${n(line.baseline)}" stroke="#0bc" stroke-width="0.25"/>`
  ).join("");
}

// A tick after every space on the line; the line's own break highlighted.
function drawBreaks(lines) {
  return lines.map((line) => {
    const tick = (x, chosen) =>
      `<line x1="${n(x)}" x2="${n(x)}" y1="${n(line.baseline - line.ascent * 0.8)}" y2="${n(line.baseline + line.descent * 0.7)}" stroke="${chosen ? "#e00" : "#999"}" stroke-width="${chosen ? 1 : 0.5}"/>`;
    const last = line.items.length - 1;
    const ticks = line.items
      .filter((item, index) => item.isSpace && index < last)
      .map((item) => tick(item.x + item.width, false));
    if (last >= 0) ticks.push(tick(line.items[last].x + line.items[last].width, true));
    return ticks.join("");
  }).join("");
}

// Span width minus natural width, drawn from the end of the natural width.
// Negative slack (an overflowing line) is drawn in red.
function drawSlack(lines) {
  return lines.map((line) => {
    const height = line.ascent * 0.3;
    const end = line.span.x0 + line.naturalWidth;
    const slack = line.span.x1 - end;
    if (Math.abs(slack) < 0.01) return "";
    const x = Math.min(end, line.span.x1);
    return `<rect x="${n(x)}" y="${n(line.baseline - height)}" width="${n(Math.abs(slack))}" height="${n(height)}" fill="${slack > 0 ? "#f80" : "#e00"}" fill-opacity="0.35"/>`;
  }).join("");
}

// Each line's tolerance zone, line.ragZone as a modifier's glue set it (Soft
// justify, Fuzzy D), at its ragged side: split between the two sides as its
// align says, as Soft justify places it, with a dashed mark where its
// line.ragTarget, if any, puts the line's end. Not on a paragraph's last
// line, which isn't stretched to it, unless line.ragLastLine.
function drawZones(lines) {
  return lines.map((line, k) => {
    if (!Number.isFinite(line.ragZone) || !(line.ragZone > 0)) return "";
    const last = k === lines.length - 1 || lines[k + 1].paragraph !== line.paragraph;
    if (last && !line.ragLastLine) return "";
    const { x0, x1 } = line.span;
    const zone = Math.min(line.ragZone, x1 - x0);
    const align = Math.min(Math.max(line.align ?? 0, 0), 1);
    const top = line.baseline - line.ascent;
    const band = (x, width) => width > 0.01
      ? `<rect x="${n(x)}" y="${n(top)}" width="${n(width)}" height="${n(line.leading)}" fill="#0a6" fill-opacity="0.15" stroke="#0a6" stroke-width="0.25"/>`
      : "";
    const target = Number.isFinite(line.ragTarget) && line.ragTarget > 0.01
      ? [x0 + line.ragTarget * align, x1 - line.ragTarget * (1 - align)]
        .filter((x, side) => (side === 0 ? align : 1 - align) > 0)
        .map((x) => `<line x1="${n(x)}" x2="${n(x)}" y1="${n(top)}" y2="${n(top + line.leading)}" stroke="#0a6" stroke-width="0.75" stroke-dasharray="1.5 1"/>`)
        .join("")
      : "";
    return band(x0, zone * align) + band(x1 - zone * (1 - align), zone * (1 - align)) + target;
  }).join("");
}

// A marker at each pin the solver kept: solid if required, dashed if
// preferred. A line no pin holds gets an open circle at the point of the
// span its align refers to, unless it's flush at the start.
function drawPins(lines) {
  return lines.map((line) => {
    const top = line.baseline - line.ascent;
    if (line.pins.length === 0) {
      if (!(line.align > 0)) return "";
      const x = line.span.x0 + line.align * (line.span.x1 - line.span.x0);
      return `<circle cx="${n(x)}" cy="${n(top)}" r="1.2" fill="none" stroke="#0a0" stroke-width="0.5"/>`;
    }
    return line.pins.map((pin) => {
      const dash = pin.required ? "" : ` stroke-dasharray="1.5 1"`;
      return `<line x1="${n(pin.x)}" x2="${n(pin.x)}" y1="${n(top)}" y2="${n(line.baseline + line.descent)}" stroke="#0a0" stroke-width="0.75"${dash}/>`;
    }).join("");
  }).join("");
}

// Lines that share a row (text wrap on both sides, run-in paragraphs) get one
// label, their meta joined left to right with " ‖ ".
function drawMeta(lines, story, frame) {
  const x = frame.x + frame.width + 8;
  const rows = new Map();
  for (const line of lines) {
    const text = formatMeta(line.meta);
    if (!text) continue;
    const key = n(line.baseline);
    if (!rows.has(key)) rows.set(key, []);
    rows.get(key).push(text);
  }
  return [...rows].map(([baseline, texts]) =>
    `<text x="${n(x)}" y="${baseline}" font-size="7" fill="#c0c">${escape(texts.join(" \u2016 "))}</text>`
  ).join("");
}

function formatMeta(meta) {
  return Object.entries(meta).map(([key, value]) => {
    if (value === true) return key;
    if (value === false || value == null) return "";
    if (typeof value === "number") return `${key} ${value.toFixed(2)}`;
    if (typeof value === "object") return `${key} ${JSON.stringify(value)}`;
    return `${key} ${value}`;
  }).filter(Boolean).join("  ");
}

function escape(text) {
  return text.replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
}
