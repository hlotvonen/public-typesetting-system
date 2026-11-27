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

// What a justified line stretches past its limits when everything is at its
// maximum: its word spaces, the gaps between words written without spaces
// (Thai, and with Thai Distributed the gaps inside them) and the gaps
// between kanji and kana (Chinese, Japanese), which may be all a line has.
export function overstretches(expansion) {
  return isWordSpace(expansion) || expansion.kind === "word" || expansion.kind === "cluster" || expansion.kind === "cjk";
}

// Single Word Justification (ctx.style.singleWord, InDesign's), for the
// modifiers that justify: how a justified line without a word space is set.
// With "full", its letter spacing may stretch past its maximum, as word
// spaces do on other lines (Justify's): call this from glue. Its overstretch
// "wordless" holds only where there's no word space and nothing else that
// may overstretch.
export function singleWordGlue(space, ctx) {
  if (space.kind === "letter" && ctx.style?.singleWord === "full") space.overstretch = "wordless";
}

// With "start", "center" or "end", where such a line goes when its pins
// can't hold it (no letter spacing to fill it with): an align for a line the
// modifier justifies; undefined for one with a word space, or with "full".
export function singleWordAlign(line, ctx) {
  const align = SINGLE_WORD_ALIGN[ctx.style?.singleWord ?? "start"];
  if (align === undefined) return undefined;
  return /\s/.test(ctx.text.slice(ctx.startChar, line.endChar).trim()) ? undefined : align;
}

const SINGLE_WORD_ALIGN = { start: 0, center: 0.5, end: 1 };

// The badness a justified line's pins hold it to (a pin's limit) at which
// the line gives up where its word spaces would be wider than width, as a
// fraction of a space (8: 800%), so it's set ragged instead; from the
// paragraph's desired word spacing and the line's own stretch. Word spaces
// stretch first. Once everything is at its maximum (line.stretch: letter
// spacing's, glyph scaling's, gaps' too), the expansions that may
// overstretch (line.soft: word spaces, and Thai's or Japanese's gaps) share
// what's left by their stretch, until their badness, 100 · (how far /
// line.stretch)³, reaches the limit (solver.js's longestOf); with no stretch,
// 10000 more, how far being measured against their natural width.
// Infinity: never (NEVER_RAG). Never under the line's own stretch. Undefined for a line without a word space
// (one word, set by Single Word Justification), one that stretches without
// limit, or one whose word spaces don't overstretch.
export const NEVER_RAG = 1e15;
export function ragCost(line, ctx, width) {
  const { natural, stretch } = line.spaces;
  const soft = line.soft;
  const desired = ctx.style.wordSpacing?.desired ?? 1;
  if (!(natural > 1e-9) || !(desired > 0) || !Number.isFinite(line.stretch)) return undefined;
  if (width === Infinity) return NEVER_RAG;
  // How much wider the word spaces get at width, and the line with them.
  const wanted = natural * Math.max(width / desired - 1, 0);
  let wider = wanted;
  if (wanted > stretch) {
    const share = soft.stretch > 1e-9 ? stretch / soft.stretch : soft.natural > 1e-9 ? natural / soft.natural : 0;
    if (!(share > 1e-9)) return undefined;
    wider = line.stretch + (wanted - stretch) / share;
  }
  // At least 100: Rag past below the maximum word spacing leaves the line
  // its stretch.
  if (line.stretch > 1e-9) return 100 * Math.max(wider / line.stretch, 1) ** 3;
  return 10000 + 100 * (wider / (soft.natural > 1e-9 ? soft.natural : natural)) ** 3;
}

// Whether the line holds a flush space (InDesign's, U+2001), between words:
// it takes all the stretch of a justified line, so a modifier that
// justifies justifies a last line with one too, as InDesign does.
export function holdsFlushSpace(line, ctx) {
  return ctx.text.slice(ctx.startChar, line.endChar).trim().includes("\u2001");
}

// The hooks of a modifier that sets spaces where its rules say (French
// punctuation spacing, Spacing patterns). spotsOf(text, params) lists them,
// each { start, end, width, bind }: text[start..end) a run of typed spaces,
// or, with start === end, a place with none, where it asks for a gap (the
// gaps hook). Either is set width word spaces wide, at the paragraph's
// desired word spacing, neither shrinking nor stretching; with bind, no line
// breaks there. A typed one's kind becomes "fixed". With width null, a typed
// one is left as it is, only bound.
export function spotHooks(spotsOf) {
  const found = new Map();
  const spots = (text, params) => {
    const key = `${JSON.stringify(params)}|${text}`;
    if (!found.has(key)) {
      if (found.size > 1000) found.clear();
      const byStart = new Map();
      const byEnd = new Map();
      for (const spot of spotsOf(text, params)) {
        if (spot.width === null ? !spot.bind : !(spot.width >= 0)) continue;
        if (spot.width !== null) byStart.set(spot.start, spot);
        if (spot.bind || !byEnd.has(spot.end)) byEnd.set(spot.end, spot);
      }
      found.set(key, { byStart, byEnd });
    }
    return found.get(key);
  };
  return {
    gaps(ctx, params) {
      return [...spots(ctx.text, params).byStart.values()].filter((s) => s.start === s.end).map((s) => s.start);
    },
    glue(space, ctx, params) {
      const spot = spots(ctx.text, params).byStart.get(space.char);
      if (!spot) return;
      if (space.kind === "gap" && spot.start === spot.end) {
        space.natural = spot.width * (space.unit ?? 0) * (ctx.style?.wordSpacing?.desired ?? 1);
      } else if ((space.kind === "space" || space.kind === "sentence") && spot.end > spot.start) {
        space.kind = "fixed";
        space.natural *= spot.width;
      } else {
        return;
      }
      space.shrink = 0;
      space.stretch = 0;
      space.overstretch = false;
      space.limits = { shrink: 0, stretch: 0 };
      delete space.more;
    },
    breakPenalty(candidate, ctx, params) {
      if (candidate.kind === "hyphen") return 0;
      return spots(ctx.text, params).byEnd.get(candidate.char)?.bind ? 10000 : 0;
    },
  };
}

// The runs of typed spaces in text, each [start, end), between two
// characters that aren't.
export function* spaceRuns(text) {
  for (const match of text.matchAll(/(?<=\S)\s+(?=\S)/gu)) yield [match.index, match.index + match[0].length];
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

// Calls visit(item, expansion, center) for every visible item and every
// expansion, in line order, center being its natural center measured from
// the line's first item; item and expansion are indices into line.items and
// line.expansions, the other one -1. A glyph that is its own expansion is
// visited as the item, at that expansion's center. Makes no objects, as it
// runs for every line tried.
export function eachNaturalCenter(line, visit) {
  const { items, expansions } = line;
  // Expansions by the item before them (slot after + 1), as linked lists,
  // those holding fewer items first.
  const head = new Int32Array(items.length + 1).fill(-1);
  const next = new Int32Array(expansions.length);
  for (let e = expansions.length - 1; e >= 0; e--) {
    const slot = expansions[e].after + 1;
    const count = expansions[e].count;
    if (head[slot] < 0 || count <= expansions[head[slot]].count) {
      next[e] = head[slot];
      head[slot] = e;
    } else {
      let before = head[slot];
      while (next[before] >= 0 && expansions[next[before]].count < count) before = next[before];
      next[e] = next[before];
      next[before] = e;
    }
  }
  let x = 0;
  let covered = -1; // the last item inside an expansion so far
  for (let k = -1; k < items.length; k++) {
    if (k > covered) {
      const item = items[k];
      if (!item.isSpace) visit(k, -1, x + item.width / 2);
      x += item.width;
    }
    for (let e = head[k + 1]; e >= 0; e = next[e]) {
      const { kind, after, count, natural } = expansions[e];
      if (kind === "glyph") visit(after + 1, -1, x + natural / 2);
      else visit(-1, e, x + natural / 2);
      x += natural;
      if (after + count > covered) covered = after + count;
    }
  }
}

// eachNaturalCenter's centers as a list of { item, center } or
// { expansion, center }.
export function naturalCenters(line) {
  const out = [];
  eachNaturalCenter(line, (item, expansion, center) => out.push(item >= 0 ? { item, center } : { expansion, center }));
  return out;
}

// The axis modifiers' position: where across the span the axis runs, and so
// how far along each line its anchor is looked for. 50% is the center.
export const AXIS_POSITION = {
  type: "number", default: 50, min: 0, max: 100, step: 1, label: "Axis position (%)",
};

// The share of the span the axis is at.
export function axisFraction(params) {
  return Math.min(Math.max(params.position ?? 50, 0), 100) / 100;
}

// The axis's x in the line's span, and the fraction it stands for.
export function axisOf(line, params) {
  const fraction = axisFraction(params);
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

// The runs, as styleRuns gets them, with OpenType features (as HarfBuzz
// writes them: "smcp", "-kern") added to the text from start to end, over
// those it has.
export function addFeatures(runs, start, end, features) {
  const out = [];
  for (const run of runs) {
    const pieces = [
      [run.start, Math.min(run.end, start), false],
      [Math.max(run.start, start), Math.min(run.end, end), true],
      [Math.max(run.start, end), run.end, false],
    ];
    for (const [from, to, more] of pieces) {
      if (to > from) out.push({ ...run, start: from, end: to, features: more ? [...(run.features ?? []), ...features] : run.features });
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

// Whether text[char] is in ranges: a character style's params.ranges, which
// a modifier a run carries gets (rangedStack in engine.js). Without ranges,
// as for a paragraph's modifier, everywhere.
export function inRanges(ranges, char) {
  return !ranges || ranges.some((range) => range.start <= char && char < range.end);
}

// For decorate: the stretches of a line's items in ranges, left to right as
// drawn, each { items, x0, x1, start, end }: items next to each other on the
// line (none a trailing space or the line's end), from x0 to x1, over
// text[start..end). An item with no character of the text (a hyphen, a
// kashida) is in with the one before it; a lineStart hook's, at the line's
// start, isn't in any.
export function stretchesIn(line, ranges) {
  const { items } = line;
  const lead = line.lead ?? 0;
  let visibleEnd = items.length;
  while (visibleEnd > 0 && (items[visibleEnd - 1].isSpace || items[visibleEnd - 1].kind === "line-end")) visibleEnd--;
  const inside = [];
  let previous = false;
  items.forEach((item, k) => {
    const isIn = k >= lead && k < visibleEnd && item.kind !== "line-end" && (item.char >= 0 ? inRanges(ranges, item.char) : previous);
    if (item.char >= 0 || k < lead) previous = isIn;
    inside.push(isIn);
  });
  // Where each item's text ends: at the next item's character after its
  // own, in the text's order.
  const chars = items.map((item) => item.char).filter((char) => char >= 0).sort((a, b) => a - b);
  const endOf = (char) => chars.find((other) => other > char) ?? char + 1;
  const order = items.map((item, k) => k).filter((k) => inside[k]).sort((a, b) => items[a].x - items[b].x);
  const out = [];
  let open = null;
  let lastOrder = -1;
  const byX = items.map((item, k) => k).sort((a, b) => items[a].x - items[b].x);
  const place = new Map(byX.map((k, at) => [k, at]));
  for (const k of order) {
    const item = items[k];
    const at = place.get(k);
    // Next to the one before, as drawn, if nothing outside the ranges is between.
    const adjacent = open && byX.slice(lastOrder + 1, at).every((j) => inside[j] || items[j].kind === "line-end");
    if (!adjacent) {
      if (open) out.push(open);
      open = { items: [], x0: Infinity, x1: -Infinity, start: Infinity, end: -Infinity };
    }
    open.items.push(item);
    open.x0 = Math.min(open.x0, item.x);
    open.x1 = Math.max(open.x1, item.x + (item.drawnWidth ?? item.width));
    if (item.char >= 0) {
      open.start = Math.min(open.start, item.char);
      open.end = Math.max(open.end, endOf(item.char));
    }
    lastOrder = at;
  }
  if (open) out.push(open);
  return out;
}

// For decorate: how far a stretch of items reaches above and below the
// baseline (points, y up), raised as they're drawn: by each item's ascent
// and descent, or with ink, by its glyph's ink where the font can say
// (font.glyphInk), so a mark sits by the letters rather than the font's
// ascender. Items with no ink (spaces) don't count, unless none has any.
export function extentOf(items, { ink = false } = {}) {
  let top = -Infinity;
  let bottom = Infinity;
  for (const item of items) {
    const raised = (item.rise ?? 0) + (item.baselineShift ?? 0);
    const box = ink && item.kind !== "box" ? item.font?.glyphInk?.(item.gid, item.variations) : null;
    if (ink && !box) continue;
    const scale = box ? item.size / item.font.upem : 0;
    // dy has the rise in it; a placeLine hook's baselineShift isn't.
    const up = box ? (item.dy ?? 0) + (item.baselineShift ?? 0) : raised;
    top = Math.max(top, (box ? box.top * scale : item.ascent ?? item.size * 0.8) + up);
    bottom = Math.min(bottom, (box ? box.bottom * scale : -(item.descent ?? item.size * 0.2)) + up);
  }
  if (Number.isFinite(top)) return { top, bottom };
  return ink ? extentOf(items) : { top: 0, bottom: 0 };
}
