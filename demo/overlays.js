// Debug overlays: one SVG group per overlay, drawn on top of the text.

import { n } from "../src/render.js";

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
  { id: "tabs", label: "Tab stops", draw: drawTabStops, enabled: true },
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

// The first paragraph's tab stops, as a tab ruler above the frame: a mark
// at each, its alignment's letter over it (the character a stop aligns on),
// and small ticks at the default stops past the last. Right to left, from
// the frame's right edge. Only for a story with a tab.
function drawTabStops(lines, story, frame) {
  const paragraph = story.paragraphs.find((p) => /[\t\u0008]/.test(p.text));
  if (!paragraph) return "";
  const { tabs = [], tabInterval = 36, direction } = paragraph.style;
  const rtl = direction === "rtl";
  const xOf = (position) => (rtl ? frame.x + frame.width - position : frame.x + position);
  const y = frame.y - 1;
  const inFrame = (position) => position >= 0 && position <= frame.width;
  const marks = tabs.filter((stop) => inFrame(stop.position)).map((stop) => {
    const x = xOf(stop.position);
    const label = stop.align === "right" ? "R" : stop.align === "center" ? "C" : stop.align === "char" ? stop.char ?? "." : "L";
    return `<path d="M${n(x)} ${n(y)}l-2.5 -4h5z" fill="#c60"/>`
      + `<text x="${n(x)}" y="${n(y - 5)}" font-size="5" font-family="sans-serif" text-anchor="middle" fill="#c60">${escapeXml(label)}${stop.leader ? " " + escapeXml(stop.leader) : ""}</text>`;
  });
  const last = Math.max(0, ...tabs.map((stop) => stop.position));
  const ticks = [];
  for (let position = (Math.floor(last / tabInterval) + 1) * tabInterval; tabInterval > 0 && inFrame(position) && ticks.length < 200; position += tabInterval) {
    ticks.push(`<line x1="${n(xOf(position))}" x2="${n(xOf(position))}" y1="${n(y)}" y2="${n(y - 2.5)}" stroke="#c60" stroke-width="0.5"/>`);
  }
  return marks.join("") + ticks.join("");
}

function escapeXml(text) {
  return String(text).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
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

// A distance from the line's start, along it, as an x: from the span's x0,
// or from its x1 in a right-to-left line.
function along(line, distance) {
  return line.direction === "rtl" ? line.span.x1 - distance : line.span.x0 + distance;
}

// The x of an item's end, in its own direction: its bidi level's, if the
// engine reordered the line, else the line's.
function endOf(line, item) {
  const rtl = item.level !== undefined ? item.level % 2 === 1 : line.direction === "rtl";
  return rtl ? item.x : item.x + item.width;
}

// A tick after every space on the line; the line's own break highlighted.
function drawBreaks(lines) {
  return lines.map((line) => {
    const tick = (x, chosen) =>
      `<line x1="${n(x)}" x2="${n(x)}" y1="${n(line.baseline - line.ascent * 0.8)}" y2="${n(line.baseline + line.descent * 0.7)}" stroke="${chosen ? "#e00" : "#999"}" stroke-width="${chosen ? 1 : 0.5}"/>`;
    const last = line.items.length - 1;
    const ticks = line.items
      .filter((item, index) => item.isSpace && index < last)
      .map((item) => tick(endOf(line, item), false));
    if (last >= 0) ticks.push(tick(endOf(line, line.items[last]), true));
    return ticks.join("");
  }).join("");
}

// Span width minus natural width, drawn from the end of the natural width.
// Negative slack (an overflowing line) is drawn in red.
function drawSlack(lines) {
  return lines.map((line) => {
    const height = line.ascent * 0.3;
    const width = line.span.x1 - line.span.x0;
    const slack = width - line.naturalWidth;
    if (Math.abs(slack) < 0.01) return "";
    const [a, b] = [along(line, line.naturalWidth), along(line, width)];
    const x = Math.min(a, b);
    return `<rect x="${n(x)}" y="${n(line.baseline - height)}" width="${n(Math.abs(slack))}" height="${n(height)}" fill="${slack > 0 ? "#f80" : "#e00"}" fill-opacity="0.35"/>`;
  }).join("");
}

// Each line's tolerance zone, line.ragZone as a modifier's rag set it (Soft
// justify, Rag shaper), at its ragged side: split between the two sides as its
// align says, as Soft justify places it, with a dashed mark where its
// line.ragTarget, if any, puts the line's end. Not on a paragraph's last
// line, which isn't stretched to it, unless line.ragLastLine.
function drawZones(lines) {
  return lines.map((line, k) => {
    if (!Number.isFinite(line.ragZone) || !(line.ragZone > 0)) return "";
    const last = k === lines.length - 1 || lines[k + 1].paragraph !== line.paragraph;
    if (last && !line.ragLastLine) return "";
    // Distances along the line, from its start.
    const width = line.span.x1 - line.span.x0;
    const zone = Math.min(line.ragZone, width);
    const align = Math.min(Math.max(line.align ?? 0, 0), 1);
    const top = line.baseline - line.ascent;
    const band = (from, length) => {
      if (!(length > 0.01)) return "";
      const x = Math.min(along(line, from), along(line, from + length));
      return `<rect x="${n(x)}" y="${n(top)}" width="${n(length)}" height="${n(line.leading)}" fill="#0a6" fill-opacity="0.15" stroke="#0a6" stroke-width="0.25"/>`;
    };
    const target = Number.isFinite(line.ragTarget) && line.ragTarget > 0.01
      ? [line.ragTarget * align, width - line.ragTarget * (1 - align)]
        .filter((d, side) => (side === 0 ? align : 1 - align) > 0)
        .map((d) => along(line, d))
        .map((x) => `<line x1="${n(x)}" x2="${n(x)}" y1="${n(top)}" y2="${n(top + line.leading)}" stroke="#0a6" stroke-width="0.75" stroke-dasharray="1.5 1"/>`)
        .join("")
      : "";
    return band(0, zone * align) + band(width - zone * (1 - align), zone * (1 - align)) + target;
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
      const x = along(line, line.align * (line.span.x1 - line.span.x0));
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
