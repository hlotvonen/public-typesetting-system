// Carets and selections on the page, for selecting text where it's set: a
// map of compose()'s lines small enough to send from the worker with each
// frame, and the page's hit testing and drawing from it. Positions are
// offsets in the story's text (its paragraphs joined by newlines), in
// points as the page is drawn. Pure: no DOM.

// The lines as the page needs them: each { top, bottom, x0, x1, rtl,
// items }, its items { x, w, c, e, r }: drawn from x, w wide, over the
// story's text from c to e (a ligature over several characters), r 1 if
// set right to left. A character's glyphs are one item (a letter and its
// marks; ß set as SS), from the first's left to the last's right, in the
// direction of the widest. Items with no character of the text (a hyphen,
// a leader) aren't in it. A warichu's characters, in lines of their own
// inside the line, are placed one after another across the warichu's
// width in the order they read, x and w, so moving and selecting go
// through them in order; each with d, { x, w, top, bottom }, where it's
// drawn, for drawing the caret and selection and hitting it.
export function caretMap(result, story) {
  const starts = [];
  let at = 0;
  for (const paragraph of story.paragraphs) {
    starts.push(at);
    at += paragraph.text.length + 1;
  }
  // Where each character's text ends: at the next character an item starts
  // with in its paragraph, or the paragraph's end.
  const charsOf = new Map();
  for (const line of result.lines) {
    if (!charsOf.has(line.paragraph)) charsOf.set(line.paragraph, new Set());
    for (const item of line.items) if (item.char >= 0) charsOf.get(line.paragraph).add(item.char);
  }
  const ends = new Map();
  for (const [paragraph, chars] of charsOf) {
    const sorted = [...chars].sort((a, b) => a - b);
    const length = story.paragraphs[paragraph]?.text.length ?? 0;
    ends.set(paragraph, new Map(sorted.map((char, k) => [char, sorted[k + 1] ?? Math.max(length, char + 1)])));
  }
  return result.lines.map((line) => {
    const start = starts[line.paragraph] ?? 0;
    const rtl = line.direction === "rtl";
    const byChar = new Map();
    for (const item of line.items) {
      if (item.char < 0) continue;
      const w = item.kind === "line-end" ? 0 : item.drawnWidth ?? item.width;
      const r = ((item.level ?? (rtl ? 1 : 0)) % 2 === 1) ? 1 : 0;
      const known = byChar.get(item.char);
      if (!known) {
        byChar.set(item.char, { x0: item.x, x1: item.x + w, widest: w, r });
        continue;
      }
      known.x0 = Math.min(known.x0, item.x);
      known.x1 = Math.max(known.x1, item.x + w);
      if (w > known.widest) Object.assign(known, { widest: w, r });
    }
    const items = [...byChar].map(([char, { x0, x1, r }]) => ({
      x: round(x0), w: round(x1 - x0), c: start + char, e: start + ends.get(line.paragraph).get(char), r,
    }));
    placeWarichu(line, items, start);
    // A line with no text (an empty paragraph) is a place for a caret.
    const empty = items.length === 0 ? { at: start } : {};
    return {
      top: round(line.baseline - line.ascent), bottom: round(line.baseline + line.descent),
      x0: round(line.span.x0), x1: round(line.span.x1), rtl, items, ...empty,
    };
  });
}

const round = (value) => Math.round(value * 100) / 100;

// A line's map items of each warichu on it, as caretMap says: d where each
// is drawn, and x and w one after another across the warichu's width, in
// its characters' order, from its right for text right to left.
function placeWarichu(line, items, start) {
  const groups = new Map();
  for (const item of line.items) {
    if (!item.warichu || item.char < 0) continue;
    if (!groups.has(item.warichu.start)) groups.set(item.warichu.start, new Map());
    const chars = groups.get(item.warichu.start);
    const w = item.drawnWidth ?? item.width;
    const box = { x0: item.x, x1: item.x + w, top: line.baseline - (item.dy ?? 0) - item.ascent, bottom: line.baseline - (item.dy ?? 0) + item.descent };
    const known = chars.get(item.char);
    if (known) Object.assign(known, { x0: Math.min(known.x0, box.x0), x1: Math.max(known.x1, box.x1) });
    else chars.set(item.char, box);
  }
  for (const chars of groups.values()) {
    const ordered = [...chars].sort((a, b) => a[0] - b[0]);
    const left = Math.min(...ordered.map(([, box]) => box.x0));
    const right = Math.max(...ordered.map(([, box]) => box.x1));
    const total = ordered.reduce((sum, [, box]) => sum + (box.x1 - box.x0), 0) || 1;
    let pen = 0;
    for (const [char, box] of ordered) {
      const item = items.find((each) => each.c === start + char);
      if (!item) continue;
      const w = ((box.x1 - box.x0) / total) * (right - left);
      Object.assign(item, {
        x: round(item.r ? right - pen - w : left + pen), w: round(w),
        d: { x: round(box.x0), w: round(box.x1 - box.x0), top: round(box.top), bottom: round(box.bottom) },
      });
      pen += w;
    }
  }
}

// The offset at a point on line k inside where one of its warichu's
// characters is drawn (d), as hit gives it; null if it's in none.
function hitDrawn(map, k, x, y) {
  for (const item of map[k].items) {
    const { d } = item;
    if (!d || x < d.x || x > d.x + d.w || y < d.top || y > d.bottom) continue;
    const after = (x - d.x > d.w / 2) !== Boolean(item.r);
    const offset = after ? item.e : item.c;
    return { offset, line: k, x: after !== Boolean(item.r) ? item.x + item.w : item.x };
  }
  return null;
}

// The offset nearest a point: on the line the point is in (or the nearest
// one), between the characters nearest it, as drawn: in the half of a
// glyph nearer its start, before its character; in the other, after.
export function hitTest(map, x, y) {
  return hit(map, x, y).offset;
}

// The same, and where it's drawn: { offset, line, x }, line an index in
// the map, as caretAt and lineAt take it, for an offset at a line's end,
// which is also the next line's start; and x, for one drawn in two places
// (where text in one direction meets text in the other).
export function hit(map, x, y) {
  let best = -1;
  let bestScore = Infinity;
  map.forEach((line, k) => {
    const dy = y < line.top ? line.top - y : y > line.bottom ? y - line.bottom : 0;
    const [left, right] = extentOf(line);
    const dx = x < left ? left - x : x > right ? x - right : 0;
    // Rows before columns: a point beside a line is on it.
    const score = dy * 1000 + dx;
    if (score < bestScore) {
      best = k;
      bestScore = score;
    }
  });
  if (best < 0) return { offset: 0, line: -1, x: 0 };
  return hitDrawn(map, best, x, y) ?? placed(map, best, offsetInLine(map[best], x), x);
}

// An offset on line k as { offset, line, x }: at its place there nearest x.
function placed(map, k, offset, x) {
  let best = null;
  for (const stop of stopsOf(map[k])) {
    if (stop.offset === offset && (!best || Math.abs(stop.x - x) < Math.abs(best.x - x))) best = stop;
  }
  return { offset, line: k, x: best ? best.x : x };
}

// The places a caret can be on a line, left to right: each { x, offset,
// side, r, item }, at each item's edges and between the characters of a
// ligature, side -1 an item's left edge, 1 its right, 0 inside it; r the
// item's; item its index in the line's items. Where two items
// meet, there are two, one for each.
function stopsOf(line) {
  if (line.items.length === 0) return [{ x: line.rtl ? line.x1 : line.x0, offset: line.at, side: 0, r: line.rtl ? 1 : 0 }];
  const stops = [];
  for (const [index, item] of line.items.entries()) {
    const n = Math.max(item.e - item.c, 1);
    for (let i = 0; i <= n; i++) {
      const fraction = i / n;
      const [left, right] = item.r ? [i === n, i === 0] : [i === 0, i === n];
      stops.push({ x: item.x + item.w * (item.r ? 1 - fraction : fraction), offset: item.c + i, side: left ? -1 : right ? 1 : 0, r: item.r, item: index });
    }
  }
  return stops.sort((a, b) => a.x - b.x);
}

// The offset on a line nearest x.
export function offsetInLine(line, x) {
  if (line.items.length === 0) return line.at ?? 0;
  let item = null;
  let distance = Infinity;
  for (const each of line.items) {
    const d = x < each.x ? each.x - x : x > each.x + each.w ? x - each.x - each.w : 0;
    if (d < distance || (d === distance && each.w > (item?.w ?? 0))) {
      item = each;
      distance = d;
    }
  }
  let fraction = item.w > 0 ? Math.min(Math.max((x - item.x) / item.w, 0), 1) : 0;
  if (item.r) fraction = 1 - fraction;
  return item.c + Math.round(fraction * (item.e - item.c));
}

function extentOf(line) {
  if (line.items.length === 0) return [line.x0, line.x1];
  return [Math.min(...line.items.map((item) => item.x)), Math.max(...line.items.map((item) => item.x + item.w))];
}

// Whether a caret at offset can be on a line: inside its text, or at its end.
const holds = (line, offset) => (line.items.length === 0 ? line.at === offset : line.items.some((item) => item.c <= offset && offset <= item.e));

// The line a caret at offset is on: the one given (hint), if it can be; else
// the line with the character after it, so at a line break, the next line's
// start; at a paragraph's end, its last line. -1 if the text isn't set.
export function lineAt(map, offset, hint) {
  if (hint !== undefined && map[hint] && holds(map[hint], offset)) return hint;
  let k = map.findIndex((line) => (line.items.length === 0 ? line.at === offset : line.items.some((item) => item.c <= offset && offset < item.e)));
  if (k < 0) k = map.findIndex((line) => line.items.some((item) => item.e === offset));
  return k;
}

// Where a caret at offset is drawn: { x, top, bottom }, on the line lineAt
// gives (hint, if it's on it), at x if that's given for that line (a place
// a click or key put it, for an offset drawn in two), or null if the text
// there isn't set. side, where formatting changes (formatting.js's
// boundaryAt): "before", at the edge of the character before it, as it's
// drawn (in a warichu, its size); "after", the one after; and toward, -1 or
// 1, the way that character is from it, for the caret's flag.
export function caretAt(map, offset, hint, x, side) {
  const k = lineAt(map, offset, hint);
  if (k < 0) return null;
  const line = map[k];
  if (line.items.length === 0) return { x: line.rtl ? line.x1 : line.x0, top: line.top, bottom: line.bottom };
  const fractionOf = (item) => (offset - item.c) / Math.max(item.e - item.c, 1);
  const inside = line.items.find((each) => each.c <= offset && offset < each.e);
  const beside = side === "before" ? line.items.find((each) => each.e === offset) : side === "after" && inside?.c === offset ? inside : null;
  if (beside) {
    // Its start's edge or its end's, as it reads.
    const end = side === "before";
    const toward = end === Boolean(beside.r) ? 1 : -1;
    const box = beside.d ? { x: beside.d.x, w: beside.d.w, top: beside.d.top, bottom: beside.d.bottom } : { x: beside.x, w: beside.w, top: line.top, bottom: line.bottom };
    return { x: toward > 0 ? box.x : box.x + box.w, top: box.top, bottom: box.bottom, toward };
  }
  // In a warichu, where its character is drawn: before the one at offset,
  // or after the one it ends, if that's in it.
  const drawn = inside?.d ? inside : !inside ? line.items.find((each) => each.e === offset && each.d) : null;
  if (drawn) {
    const fraction = fractionOf(drawn);
    return { x: drawn.d.x + drawn.d.w * (drawn.r ? 1 - fraction : fraction), top: drawn.d.top, bottom: drawn.d.bottom };
  }
  if (x !== undefined && k === hint) return { x, top: line.top, bottom: line.bottom };
  const item = inside ?? line.items.find((each) => each.e === offset);
  const fraction = fractionOf(item);
  return { x: item.x + item.w * (item.r ? 1 - fraction : fraction), top: line.top, bottom: line.bottom };
}

// Where text in one direction meets text in the other, two offsets are
// in one place (in "abc" and a right-to-left word after it, after "abc"
// and at the word's start): Left and Right go from one to the other there
// (moveHorizontally), as from one side of a change of formatting to the
// other. A caret at offset there, at x on the line lineAt gives (hint, if
// it's on it): { toward, direction }, toward -1 if it's at the edge of the
// item to its left, 1 to its right; direction that item's, 1 left to
// right, -1 right to left. Null if it's at no such place. The two edges
// may be apart by letter spacing or justification, or overlap, letter
// spacing tightened: facing each other, they're one place.
export function junctionAt(map, offset, hint, x) {
  const k = lineAt(map, offset, hint);
  if (k < 0) return null;
  const stops = stopsOf(map[k]);
  const at = x ?? caretAt(map, offset, k)?.x;
  for (const stop of stops) {
    if (stop.offset !== offset || stop.side === 0 || Math.abs(stop.x - at) > EPSILON) continue;
    // The edge facing it: the nearest of the other side's edges of another
    // item on its open side, however far letter spacing or justification
    // put it, or a little over it, letter spacing tightened (TIGHT); one
    // place to the caret, if it's written the other way: where two written
    // the same way meet (letters of a word overlapping more than TIGHT),
    // the direction doesn't change.
    let facing = null;
    for (const each of stops) {
      if (each.side !== -stop.side || each.item === stop.item) continue;
      if (stop.side > 0 ? each.x < stop.x - TIGHT : each.x > stop.x + TIGHT) continue;
      if (!facing || Math.abs(each.x - stop.x) < Math.abs(facing.x - stop.x)) facing = each;
    }
    if (facing && facing.offset !== offset && Boolean(facing.r) !== Boolean(stop.r)) return { toward: -stop.side, direction: stop.r ? -1 : 1 };
  }
  return null;
}

// Up (direction -1) or down (1) from line k, as drawn: the offset nearest x
// on the nearest line above or below, { offset, line, x } as hit gives it.
// Past the first line, the text's start; past the last, its end.
export function moveVertically(map, k, direction, x) {
  const current = map[k];
  let best = -1;
  let bestScore = Infinity;
  map.forEach((line, j) => {
    const dy = direction > 0 ? line.top - current.top : current.top - line.top;
    if (dy <= 0.01) return;
    const [left, right] = extentOf(line);
    const score = dy * 1000 + (x < left ? left - x : x > right ? x - right : 0);
    if (score < bestScore) {
      best = j;
      bestScore = score;
    }
  });
  if (best >= 0) return placed(map, best, offsetInLine(map[best], x), x);
  // The text's start or end, and its line.
  const offsets = map.map((line) => (line.items.length === 0 ? [line.at, line.at]
    : [Math.min(...line.items.map((item) => item.c)), Math.max(...line.items.map((item) => item.e))]));
  const pick = direction > 0 ? Math.max(...offsets.map(([, e]) => e)) : Math.min(...offsets.map(([c]) => c));
  const line = offsets.findIndex(([c, e]) => (direction > 0 ? e : c) === pick);
  return placed(map, line, pick, direction > 0 ? Infinity : -Infinity);
}

const EPSILON = 0.01;
// How far two items' edges may overlap, letter spacing tightened, and be
// one place to the caret (junctionAt), in points.
const TIGHT = 1;

// Left (direction -1) or right (1) from a caret at offset, as drawn, in
// text in either direction: to the next place on its line that side
// ({ offset, line, x } as hit gives it), past those of its own offset
// before it (two items' edges a letter spacing apart are one place to the
// caret). Where two items meet, first the edge of the one it's leaving,
// then the other's. Off a line's end, in its
// direction, to the next line's start; off its start, to the line before's
// end; each the first place there that isn't the offset it left. At the
// text's start or end, it stays. from: { line, x }, where the caret is
// drawn, if it's known.
export function moveHorizontally(map, offset, direction, from = {}) {
  const k = lineAt(map, offset, from.line);
  if (k < 0) return null;
  const line = map[k];
  const x = from.x !== undefined && from.line === k ? from.x : caretAt(map, offset, k).x;
  const stops = stopsOf(line);
  // Where text in one direction meets text in the other, two offsets are
  // in one place (junctionAt): at the edge of the item on the side it's
  // leaving, first to the edge of the other, there.
  // Not to the other edge of the item it's at, one with no width (the
  // space where a warichu's lines break): it would come back there.
  const leaving = stops.filter((stop) => stop.offset === offset && Math.abs(stop.x - x) <= EPSILON && stop.side === direction);
  if (leaving.length > 0) {
    const other = stops.find((stop) => Math.abs(stop.x - x) <= EPSILON && stop.offset !== offset && stop.side === -direction
      && !leaving.some((each) => each.item === stop.item));
    if (other) return { offset: other.offset, line: k, x: other.x };
  }
  const ahead = stops.filter((stop) => (direction > 0 ? stop.x > x + EPSILON : stop.x < x - EPSILON));
  if (direction < 0) ahead.reverse();
  while (ahead.length > 0 && ahead[0].offset === offset) ahead.shift();
  if (ahead.length > 0) {
    const nearest = direction > 0 ? Math.min(...ahead.map((stop) => stop.x)) : Math.max(...ahead.map((stop) => stop.x));
    const tied = ahead.filter((stop) => Math.abs(stop.x - nearest) <= EPSILON);
    const stop = tied.find((each) => each.side === direction) ?? tied.find((each) => each.side === 0) ?? tied[0];
    return { offset: stop.offset, line: k, x: stop.x };
  }
  const forward = (direction > 0) !== line.rtl;
  const j = k + (forward ? 1 : -1);
  if (!map[j]) return { offset, line: k, x };
  // The line's places in its reading order, from its start or its end.
  const reading = map[j].rtl ? stopsOf(map[j]).reverse() : stopsOf(map[j]);
  const candidates = forward ? reading : reading.reverse();
  const stop = candidates.find((each) => each.offset !== offset) ?? candidates[0];
  return { offset: stop.offset, line: j, x: stop.x };
}

// A line's start and end in the text, for Home and End: { start, end }. A
// line that breaks at a space ends before it, so its end is on it, not at
// the next line's start.
export function lineEdges(map, k, text) {
  const line = map[k];
  if (line.items.length === 0) return { start: line.at, end: line.at };
  const start = Math.min(...line.items.map((item) => item.c));
  let end = Math.max(...line.items.map((item) => item.e));
  const wraps = map.some((other) => other !== line && other.items.some((item) => item.c === end));
  if (wraps && end > start && /\s/u.test(text[end - 1] ?? "")) end--;
  return { start, end };
}

// The place at line k's left (direction -1) or right (1) edge, as drawn
// (where Cmd+Left and Cmd+Right go): { offset, line, x }. Its ends are
// lineEdges', a space where it wraps left out; where two places are drawn
// there, one of them, so typing goes on from the line's start or end.
export function lineSide(map, k, direction, text) {
  const line = map[k];
  if (!line) return null;
  const edges = lineEdges(map, k, text);
  const stops = stopsOf(line).filter((stop) => stop.offset >= edges.start && stop.offset <= edges.end);
  if (stops.length === 0) return { offset: edges.start, line: k, x: line.rtl ? line.x1 : line.x0 };
  const far = direction > 0 ? Math.max(...stops.map((stop) => stop.x)) : Math.min(...stops.map((stop) => stop.x));
  const tied = stops.filter((stop) => Math.abs(stop.x - far) <= EPSILON);
  const stop = tied.find((each) => each.offset === edges.start || each.offset === edges.end)
    ?? tied.find((each) => each.side === direction) ?? tied[0];
  return { offset: stop.offset, line: k, x: stop.x };
}

// The selection from start to end as rectangles, each { x, top, width,
// height }: on each line, one over each stretch of what's selected, as
// drawn, so text in both directions may need more than one.
export function selectionRects(map, start, end) {
  const rects = [];
  if (!(end > start)) return rects;
  for (const line of map) {
    const spans = [];
    for (const item of line.items) {
      const from = Math.max(item.c, start);
      const to = Math.min(item.e, end);
      if (to <= from) continue;
      const characters = Math.max(item.e - item.c, 1);
      let [a, b] = [(from - item.c) / characters, (to - item.c) / characters];
      if (item.r) [a, b] = [1 - b, 1 - a];
      // A line's end (a forced break) or a zero-width item: a sliver, so it shows.
      const width = item.w > 0 ? item.w * (b - a) : 3;
      // A warichu's character: where it's drawn, on its own line.
      if (item.d) rects.push({ x: item.d.x + item.d.w * a, top: item.d.top, width: item.d.w * (b - a), height: item.d.bottom - item.d.top });
      else spans.push([item.x + item.w * a, item.x + item.w * a + width]);
    }
    spans.sort((p, q) => p[0] - q[0]);
    for (const [x0, x1] of spans) {
      const last = rects[rects.length - 1];
      if (last && last.top === line.top && x0 <= last.x + last.width + 0.01) last.width = Math.max(last.width, x1 - last.x);
      else rects.push({ x: x0, top: line.top, width: x1 - x0, height: line.bottom - line.top });
    }
  }
  return rects;
}

// The word around an offset, for a double click: { start, end } of the
// letters and digits there, or of the one other character.
export function wordAt(text, offset) {
  const isWord = (char) => /[\p{L}\p{N}\p{M}_'’-]/u.test(char ?? "");
  let start = Math.min(Math.max(offset, 0), text.length);
  if (!isWord(text[start]) && isWord(text[start - 1])) start--;
  if (!isWord(text[start])) return { start, end: Math.min(start + 1, text.length) };
  let end = start;
  while (start > 0 && isWord(text[start - 1])) start--;
  while (end < text.length && isWord(text[end])) end++;
  return { start, end };
}
