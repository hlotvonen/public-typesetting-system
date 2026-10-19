// Shared helpers for modifiers. Plain ES2020, no browser APIs.

// Index of the last item that isn't a trailing space, or -1.
export function lastVisible(line) {
  let last = line.items.length - 1;
  while (last >= 0 && line.items[last].isSpace) last--;
  return last;
}

// Left and right edge of the visible items at their current x, or null.
export function inkExtent(line) {
  const last = lastVisible(line);
  if (last < 0) return null;
  const item = line.items[last];
  return { left: line.items[0].x, right: item.x + (item.drawnWidth ?? item.width) };
}

// A space between words, as opposed to letter spacing or a glyph's own
// expansion.
export function isWordSpace(expansion) {
  return expansion.kind === "space" || expansion.kind === "sentence";
}

// Lets an expansion shrink and stretch as far as the paragraph's
// justification settings allow (its limits, set by the engine), in all its
// parts. { stretch: false } leaves it shrinking only.
export function applyLimits(expansion, { shrink = true, stretch = true } = {}) {
  const { limits } = expansion;
  if (!limits) return;
  if (shrink) expansion.shrink = limits.shrink;
  if (stretch) expansion.stretch = limits.stretch;
  if (limits.more) {
    expansion.more = limits.more.map((part, n) => ({
      priority: part.priority,
      shrink: shrink ? part.shrink : expansion.more?.[n]?.shrink ?? 0,
      stretch: stretch ? part.stretch : expansion.more?.[n]?.stretch ?? 0,
    }));
  }
}

// The natural center of every visible item and every expansion, in line
// order, as { item, center } or { expansion, center } (indices into
// line.items and line.expansions), measured from the line's first item. A
// glyph that is its own expansion is listed as the item, at that expansion's
// center.
export function naturalCenters(line) {
  const { items, expansions } = line;
  const byAfter = new Map();
  expansions.forEach((e, i) => {
    if (!byAfter.has(e.after)) byAfter.set(e.after, []);
    byAfter.get(e.after).push(i);
  });
  for (const list of byAfter.values()) list.sort((a, b) => expansions[a].count - expansions[b].count);
  const inside = new Array(items.length).fill(-1);
  expansions.forEach((e, i) => { for (let j = 1; j <= e.count; j++) inside[e.after + j] = i; });

  const out = [];
  let x = 0;
  for (let k = -1; k < items.length; k++) {
    if (k >= 0 && inside[k] < 0) {
      if (!items[k].isSpace) out.push({ item: k, center: x + items[k].width / 2 });
      x += items[k].width;
    }
    for (const e of byAfter.get(k) ?? []) {
      const { kind, after, natural } = expansions[e];
      if (kind === "glyph") out.push({ item: after + 1, center: x + natural / 2 });
      else out.push({ expansion: e, center: x + natural / 2 });
      x += natural;
    }
  }
  return out;
}

// The axis modifiers' position: where across the span the axis runs, and so
// how far along each line its anchor is looked for. 50% is the center.
export const AXIS_POSITION = {
  type: "number", default: 50, min: 0, max: 100, step: 1, label: "Axis position (%)",
};

// The axis's x in the line's span, and the fraction it stands for.
export function axisOf(line, params) {
  const fraction = Math.min(Math.max(params.position ?? 50, 0), 100) / 100;
  return { fraction, x: line.span.x0 + fraction * (line.span.x1 - line.span.x0) };
}

// The runs, as styleRuns gets them, with the text from start to end
// restyled: attributes over each run there, the runs split at start and end.
export function restyle(runs, start, end, attributes) {
  const out = [];
  for (const run of runs) {
    const pieces = [
      [run.start, Math.min(run.end, start), {}],
      [Math.max(run.start, start), Math.min(run.end, end), attributes],
      [Math.max(run.start, end), run.end, {}],
    ];
    for (const [from, to, more] of pieces) {
      if (to > from) out.push({ ...run, ...more, start: from, end: to });
    }
  }
  return out;
}

// The leading of text a modifier resizes: auto, so it gets the room its size
// needs, or the paragraph's.
export const RUN_LEADING = {
  type: "select", default: "auto", label: "Leading",
  options: [{ value: "auto", label: "Auto" }, { value: "paragraph", label: "Paragraph's" }],
};

export function leadingFor(params) {
  return params.leading === "auto" ? { leading: "auto" } : {};
}
