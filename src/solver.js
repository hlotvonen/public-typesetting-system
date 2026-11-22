// Glue and pins → item positions. Pure, like the engine.
//
// Expansions are the line's flexible parts: a natural width and how far it
// may shrink or stretch, placed after an item. They may contain items that
// move with them: a word space contains its space glyphs, a scaled glyph
// contains itself, letterspacing contains nothing. An expansion has one or
// more parts, each with a priority: lower priorities shrink and stretch first,
// so word spaces can be used before letterspacing, as in InDesign.
//
// A line has points that can be pinned: its start, the center of each
// expansion, the center of each visible item, and its end. Each point has a
// key that orders it along the line: item k is k, an expansion is the center
// of the items it spans (after + (count + 1) / 2, so letterspacing after item
// k is k + 0.5 and a glyph's own expansion is its index), start is -1 and end
// is the item count. Pins split the line into segments; each segment between
// two pins stretches or shrinks its own expansions to its pinned length.

const EPSILON = 1e-6;

// One space expansion per run of spaces between the first and last visible
// item. Its natural width is the spaces' widths × desired (the paragraph's
// desired word spacing), but for fixed spaces' (item.fixed), their own; a
// run of only fixed spaces is no expansion.
export function findExpansions(items, desired = 1) {
  let first = 0;
  while (first < items.length && items[first].isSpace) first++;
  let last = items.length - 1;
  while (last >= 0 && items[last].isSpace) last--;

  const expansions = [];
  for (let i = first + 1; i < last; i++) {
    if (!items[i].isSpace) continue;
    let end = i;
    while (items[end + 1].isSpace) end++;
    let natural = 0;
    let fixed = 0;
    for (let k = i; k <= end; k++) {
      if (items[k].fixed) fixed += items[k].width;
      else natural += items[k].width;
    }
    const start = i;
    i = end;
    if (items.slice(start, end + 1).every((item) => item.fixed)) continue;
    expansions.push({
      after: start - 1, count: end - start + 1, kind: "space", natural: natural * desired + fixed, shrink: 0, stretch: 0,
    });
  }
  return expansions;
}

function expansionKey(e) {
  return e.after + (e.count + 1) / 2;
}

// Cost of each preferred group that had to be dropped: more than any line
// that keeps its pins within their limits, so pins are given up when they
// can't be met: a one-word line can't be justified. Spaces that may
// overstretch (Justify's) go past their limits only until that's as bad as
// dropping the pins (a badness of a million is about 21.5 times their
// stretch); further, the pins are dropped, so two words aren't stretched
// across a line that one word alone would leave. A pin's dropCost, if any,
// is its group's cost instead (the highest in the group): 0 for pins that
// hold only if they fit, the line then costing as one without them. A pin's
// limit, if any, is the badness its group's spaces overstretch to instead
// (the highest in the group), the dropCost still being what dropping it
// costs: a line may give up sooner than its pins cost, without lines that
// give up costing less (the composer would rather break a line into several
// it drops than one it drops). Past its dropCost, the line costs no more
// than its dropCost (capOf): no more than dropping its pins, or a line of
// one word, would.
export const DROPPED_PENALTY = 1e6;

// How long a segment may get: its natural width and stretch, or, if it may
// overstretch, until its badness reaches limit (what dropping the pins that
// stretch it costs). Infinity for no limit.
export function longestOf(s, limit = Infinity) {
  if (!s.soft || s.stretch === Infinity) return s.natural + s.stretch;
  if (limit === Infinity) return Infinity;
  if (s.stretch > EPSILON) return s.natural + s.stretch * Math.cbrt(Math.max(limit, 0) / 100);
  const over = s.over ?? s.glue;
  if (over > EPSILON && limit > 10000) return s.natural + over * Math.cbrt((limit - 10000) / 100);
  return s.natural;
}

// An expansion whose overstretch is "wordless" (letter spacing, with Single
// Word Justification's Full Justify) overstretches only where its segment
// has no word space and nothing else that may: a line of one word. Past
// their stretch these share by their natural widths, or by their units (the
// space width letter spacing is measured in) if they have none, which is
// also what their badness is measured against.
export function wordlessWeight(e) {
  return e.natural > EPSILON ? e.natural : Math.max(e.unit ?? 0, 0);
}

// Ragged lines cost by the room they leave, as Adobe's Paragraph Composer
// sets them: their demerits, (10 + cost)², grow as the square of the room,
// 100 · (1 + (room / RAG_ROOM)²), so a line leaving RAG_ROOM points costs as
// much again as a full line, and one leaving 20 points as much more as a
// hyphen at the usual penalty, 50. Fitted to InDesign's breaks
// (tests/break-probe.mjs; 97 paragraphs, 10.5 to 19 pt, columns 174 to 530
// pt): in points, whatever the size or measure, as theirs are. A modifier
// may set line.ragZone, points of room the line may leave at that cost: room
// past it costs more, steeply, 100 at one zone's width past it, so lines end
// in the zone wherever they can. It may also set line.ragTarget, the room the
// line should leave: the cost is then for the distance from it, either way,
// so a line fuller than its target costs as one that ends as far short of
// it; and with a zone wider than the target, 100 at the room between them,
// so a line misses its target only where that buys something. A target of 0
// is no target.
export const RAG_ROOM = 4;

// groups: the pins from each pins() call, in stack order. Required pins all
// apply; each group's preferred pins are kept or dropped together. A line no
// pin holds is placed by line.align: 0 at the span's start, 1 at its end.
// options.isLastLine leaves out the ragged cost, as the last line of a
// paragraph is expected to be short (TeX's \parfillskip), unless a
// modifier's glue set line.ragLastLine, to set it as the others.
//
// Returns { feasible, xs, widths, parts, kept, dropped, ratios, cost,
// fitness, unused }: xs are the item x positions, widths each expansion's width,
// parts how much each expansion's parts changed (by expansion, then part),
// kept the pins applied, ratios each glued segment's expansion width over its
// natural width, cost { total, glue, ragged, dropped }, fitness TeX's
// class for the line: 0 tight, 1 decent, 2 loose, 3 very loose, and unused
// the room the line leaves in its span.
//
// options.positions: false leaves out xs and widths, for a line only tried:
// its cost, fitness, pins and parts are as with them.
export function solve(line, groups, options = {}) {
  const model = modelOf(line);
  const points = (pins) => pins.map((pin) => pointOf(model, pin)).filter(Boolean);

  const all = groups.flat();
  let kept = points(all.filter((pin) => pin.required));
  const dropped = [];
  let droppedCost = 0;
  let cap = Infinity;
  const feasible = check(model, kept);
  if (feasible) {
    for (const group of groups) {
      const preferred = points(group.filter((pin) => !pin.required));
      if (preferred.length === 0) continue;
      if (!check(model, [...kept, ...preferred], limitOf(group))) {
        dropped.push(...preferred);
        droppedCost += dropCostOf(group);
        continue;
      }
      cap = Math.min(cap, capOf(group));
      const isNew = (pin) => !kept.some((k) => k.id === pin.id && Math.abs(k.x - pin.x) <= EPSILON);
      kept.push(...preferred.filter(isNew));
    }
  } else {
    kept = [];
  }

  const { xs, widths, parts, segments, unused } = layout(model, sorted(kept), line.align ?? 0, options.positions !== false);
  const ratios = segments
    .filter((s) => s.glue > EPSILON)
    .map((s) => (s.glue + s.diff) / s.glue);

  const width = model.span.x1 - model.span.x0;
  const extra = options.extraStretch ?? 0;
  const glue = Math.min(glueOf(segments, extra), cap);
  const ragged = (options.isLastLine && !line.ragLastLine) || width <= 0 ? 0 : raggedCost(unused, width, line.ragZone, line.ragTarget, extra);
  const cost = { total: glue + ragged + droppedCost, glue, ragged, dropped: droppedCost };
  return { feasible, xs, widths, parts, kept, dropped, ratios, cost, fitness: fitnessOf(segments), unused };
}

// What dropping a group's preferred pins costs: the highest of their
// dropCosts, DROPPED_PENALTY for a pin without one.
function dropCostOf(group) {
  let cost = 0;
  for (const pin of group) {
    if (!pin.required) cost = Math.max(cost, Number.isFinite(pin.dropCost) ? Math.max(pin.dropCost, 0) : DROPPED_PENALTY);
  }
  return cost;
}

// How far a group's preferred pins let their spaces overstretch: the highest
// of their limits, or of their dropCosts for pins without one (dropCostOf).
export function limitOf(group) {
  let limit = 0;
  for (const pin of group) {
    if (pin.required) continue;
    const own = Number.isFinite(pin.limit) ? Math.max(pin.limit, 0) : dropCostOf([pin]);
    limit = Math.max(limit, own);
  }
  return limit;
}

// The most a line whose group's preferred pins are kept costs (its glue):
// their dropCost, if their limit is past it; else Infinity, no cap.
export function capOf(group) {
  const cost = dropCostOf(group);
  return limitOf(group) > cost ? cost : Infinity;
}

// The cost of `unused` room in a ragged line (RAG_ROOM), uncapped, so the
// paragraph composer can still tell a line just past its zone from one far
// past it. Past a zone of 0, 10000 and the usual cost of the room past it.
// extra: emergency stretch, points more room the usual cost allows.
export function raggedCost(unused, width, zone, target, extra = 0) {
  const reach = RAG_ROOM + extra;
  const usual = (room) => 10 * Math.sqrt(1 + (Math.max(room, 0) / reach) ** 2) - 10;
  const targeted = Number.isFinite(target) && target > 0;
  let cost = !targeted ? usual(unused)
    : zone > target ? 100 * (Math.abs(unused - target) / (zone - target)) ** 3
    : usual(Math.abs(unused - target));
  const past = Number.isFinite(zone) ? unused - Math.max(zone, 0) : 0;
  if (past > EPSILON) cost += zone > EPSILON ? 100 * (past / zone) ** 3 : 10000 + usual(past);
  return cost;
}

// The segments' badness, their glue's part of a line's cost. extra:
// emergency stretch (TeX's \emergencystretch), points more stretch for the
// line, shared by the stretching segments by their natural width, for the
// cost only: positions are solved without it.
export function glueOf(segments, extra = 0) {
  let glue = 0;
  if (!(extra > 0)) {
    for (const s of segments) glue += badness(s);
    return glue;
  }
  let natural = 0;
  let stretching = 0;
  for (const s of segments) {
    if (s.diff > 0) {
      natural += Math.max(s.glue, 0);
      stretching++;
    }
  }
  for (const s of segments) {
    if (!(s.diff > 0) || s.stretch === Infinity) {
      glue += badness(s);
      continue;
    }
    const share = natural > EPSILON ? (extra * Math.max(s.glue, 0)) / natural : extra / stretching;
    glue += badness({ ...s, stretch: s.stretch + share });
  }
  return glue;
}

// TeX's fitness class, from the segment that went furthest.
export function fitnessOf(segments) {
  let worst = null;
  for (const s of segments) {
    if (!worst || badness(s) > badness(worst)) worst = s;
  }
  const b = worst ? badness(worst) : 0;
  if (b <= 12) return 1;
  if (worst.diff < 0) return 0;
  return b > 99 ? 3 : 2;
}

// TeX-style badness, 100 · |ratio|³, where ratio is how far the segment's
// expansions went relative to how far they may go. Infinite stretch is
// measured relative to the expansions' natural width instead, but costs
// nothing if an expansion with it is fill (a flush space's, as TeX's fil
// glue): s.fill. Unlike TeX's,
// it isn't capped at 10000, so the paragraph composer can still tell very
// loose lines apart. Overstretching expansions with no stretch at all are
// infinitely bad: 10000, plus their stretch measured against natural width.
export function badness(s) {
  if (Math.abs(s.diff) < EPSILON) return 0;
  const ratio = (limit) => 100 * Math.abs(s.diff / limit) ** 3;
  if (s.diff < 0) return s.shrink > EPSILON ? ratio(s.shrink) : 0;
  if (s.stretch === Infinity) return !s.fill && s.glue > EPSILON ? ratio(s.glue) : 0;
  if (s.stretch > EPSILON) return ratio(s.stretch);
  const over = s.over ?? s.glue;
  return 10000 + (over > EPSILON ? ratio(over) : 0);
}

function modelOf(line) {
  const { items, expansions, span } = line;
  const byAfter = expansionsByAfter(expansions);
  const inside = insideOf(items, expansions);

  // Each expansion's parts: the primary one (shrink, stretch, priority) and
  // any more. An expansion holding items can't shrink below zero.
  const count = expansions.length;
  const parts = new Array(count);
  const shrink = new Float64Array(count);
  const stretch = new Float64Array(count);
  const overstretch = new Uint8Array(count); // 1 overstretch, 2 "wordless"
  const spaced = new Uint8Array(count); // a word space
  const keys = new Float64Array(count);
  for (let i = 0; i < count; i++) {
    const e = expansions[i];
    let room = e.count > 0 ? Math.max(e.natural, 0) : Infinity;
    const part = (priority, partShrink, partStretch) => {
      const s = Math.min(Math.max(partShrink ?? 0, 0), room);
      room -= s;
      return { priority: priority ?? 0, shrink: s, stretch: Math.max(partStretch ?? 0, 0) };
    };
    const list = [part(e.priority, e.shrink, e.stretch)];
    if (e.more) for (const more of e.more) list.push(part(more.priority, more.shrink, more.stretch));
    let shrinkSum = 0;
    let stretchSum = 0;
    for (const p of list) {
      shrinkSum += p.shrink;
      stretchSum += p.stretch;
    }
    parts[i] = list;
    shrink[i] = shrinkSum;
    stretch[i] = stretchSum;
    overstretch[i] = e.overstretch === "wordless" ? 2 : e.overstretch ? 1 : 0;
    spaced[i] = e.kind === "space" || e.kind === "sentence" ? 1 : 0;
    keys[i] = expansionKey(e);
  }
  return {
    items, span, expansions, byAfter, inside, parts, keys,
    natural: null, // naturally()
    segments: new Map(), // segment(), by the points' ids
    start: { id: "start", key: -1, pos: 0 },
    end: { id: "end", key: items.length, pos: line.naturalWidth },
    shrink, stretch, overstretch, spaced,
  };
}

// Expansion indices by the item they follow, letterspacing (nothing inside)
// before an expansion that holds the next items.
function expansionsByAfter(expansions) {
  const byAfter = new Map();
  for (let i = 0; i < expansions.length; i++) {
    const list = byAfter.get(expansions[i].after);
    if (list) list.push(i);
    else byAfter.set(expansions[i].after, [i]);
  }
  for (const list of byAfter.values()) if (list.length > 1) list.sort((a, b) => expansions[a].count - expansions[b].count);
  return byAfter;
}

const NONE = [];

// For each item, the expansion it's inside, if any.
function insideOf(items, expansions) {
  const inside = new Int32Array(items.length).fill(-1);
  for (let i = 0; i < expansions.length; i++) {
    const e = expansions[i];
    for (let j = 1; j <= e.count; j++) inside[e.after + j] = i;
  }
  return inside;
}

// Lays the line out from 0 with each expansion at widthOf(index). Returns the
// items' x and each expansion's start.
function walk(items, expansions, byAfter, inside, widthOf) {
  const xs = [];
  const starts = [];
  let x = 0;
  for (let k = -1; k < items.length; k++) {
    if (k >= 0 && inside[k] < 0) {
      xs[k] = x;
      x += items[k].width;
    }
    for (const e of byAfter.get(k) ?? NONE) {
      starts[e] = x;
      x = spread(items, expansions[e], x, widthOf(e), xs);
    }
  }
  return { xs, starts };
}

// Places the items inside an expansion across `width`, in proportion to
// their widths, from x. Returns the x after it.
function spread(items, expansion, x, width, out) {
  const { after, count } = expansion;
  let total = 0;
  for (let j = 1; j <= count; j++) total += items[after + j].width;
  for (let j = 1; j <= count; j++) {
    out[after + j] = x;
    x += total > 0 ? width * items[after + j].width / total : width / count;
  }
  return count === 0 ? x + width : x;
}

// Natural x of each item, with the items inside an expansion spread over
// its natural width, and the natural x where each expansion starts: { xs,
// starts }, made once, for pins on items and expansions.
function naturally(model) {
  const { items, expansions, byAfter, inside } = model;
  model.natural ??= walk(items, expansions, byAfter, inside, (e) => expansions[e].natural);
  return model.natural;
}

// The pin as a point: { ...pin, id, key, pos }, pos being its natural x from
// the line's first item. Null for a pin to nothing.
function pointOf(model, pin) {
  const { items, expansions } = model;
  if (pin.at === "start") return { ...pin, ...model.start };
  if (pin.at === "end") return { ...pin, ...model.end };
  if (pin.at === "expansion") {
    const i = pin.expansion;
    if (!Number.isInteger(i) || i < 0 || i >= expansions.length) return null;
    return {
      ...pin, id: `expansion ${i}`, key: expansionKey(expansions[i]),
      pos: naturally(model).starts[i] + expansions[i].natural / 2,
    };
  }
  if (pin.at === "item") {
    const k = pin.item;
    if (!Number.isInteger(k) || k < 0 || k >= items.length || items[k].isSpace) return null;
    // A glyph that is its own expansion (scaled) is pinned by that expansion's center.
    const e = model.inside[k];
    if (e >= 0) {
      return {
        ...pin, id: `item ${k}`, key: expansionKey(expansions[e]), within: e,
        pos: naturally(model).starts[e] + expansions[e].natural / 2,
      };
    }
    return { ...pin, id: `item ${k}`, key: k, pos: naturally(model).xs[k] + items[k].width / 2 };
  }
  return null;
}

// Expansions between points a and b: whole ones strictly between, half of a
// pinned one at either end. Returns { natural, glue, shrink, stretch, soft,
// pieces }; soft if any of them may stretch past its stretch. Made once
// for each pair of points: don't change it.
function segment(model, a, b) {
  const id = `${a.id}|${b.id}`;
  let s = model.segments.get(id);
  if (s) return s;
  const { expansions, keys } = model;
  const pieces = [];
  let glue = 0;
  let shrink = 0;
  let stretch = 0;
  let soft = false;
  let wordless = 0;
  let spaced = false;
  let fill = false;
  for (let i = 0; i < keys.length; i++) {
    const key = keys[i];
    if (key < a.key || key > b.key) continue;
    const piece = key === a.key ? { i, f: 0.5, half: "right" } : key === b.key ? { i, f: 0.5, half: "left" } : { i, f: 1 };
    pieces.push(piece);
    glue += expansions[i].natural * piece.f;
    shrink += model.shrink[i] * piece.f;
    stretch += model.stretch[i] * piece.f;
    if (model.overstretch[i] === 1) soft = true;
    else if (model.overstretch[i] === 2) wordless += wordlessWeight(expansions[i]) * piece.f;
    if (model.spaced[i]) spaced = true;
    if (expansions[i].fill && model.stretch[i] === Infinity) fill = true;
  }
  // Wordless: its "wordless" expansions overstretch (wordlessWeight).
  const lone = !soft && !spaced && wordless > EPSILON;
  s = { natural: b.pos - a.pos, glue, shrink, stretch, soft: soft || lone, wordless: lone, over: lone ? wordless : glue, fill, pieces };
  model.segments.set(id, s);
  return s;
}

function sorted(points) {
  return [...points].sort((p, q) => p.key - q.key || p.pos - q.pos);
}

// Can all pins be met, with the line inside its span and no expansion past
// its shrink or stretch? limit: how bad an overstretched segment may get
// (longestOf), the cost of dropping the pins being tried.
function check(model, pins, limit = Infinity) {
  const { span } = model;
  const points = sorted(pins);
  if (points.length === 0) {
    const whole = segment(model, model.start, model.end);
    return whole.natural - whole.shrink <= span.x1 - span.x0 + EPSILON;
  }
  for (let n = 1; n < points.length; n++) {
    const a = points[n - 1];
    const b = points[n];
    if (a.id === b.id) {
      if (Math.abs(a.x - b.x) > EPSILON) return false;
      continue;
    }
    const s = segment(model, a, b);
    const length = b.x - a.x;
    if (length < s.natural - s.shrink - EPSILON || length > longestOf(s, limit) + EPSILON) return false;
  }
  const first = points[0];
  const last = points[points.length - 1];
  const left = segment(model, model.start, first);
  const right = segment(model, last, model.end);
  return first.x - (left.natural - left.shrink) >= span.x0 - EPSILON
    && last.x + (right.natural - right.shrink) <= span.x1 + EPSILON;
}

// Changes the expansions between points a and b by `diff` (positive:
// stretch). Writes each expansion's change to its left and right half, and
// each part's change to partDeltas. Returns the segment.
function distribute(model, a, b, diff, halves, partDeltas) {
  const s = segment(model, a, b);
  if (Math.abs(diff) < EPSILON) return { ...s, diff: 0 };
  const parts = shares(model, s, diff);
  if (!parts) return { ...s, diff: 0 };
  for (const { piece, i, p, delta } of parts) {
    partDeltas[i][p] += delta;
    if (piece.f === 1) {
      halves.left[i] += delta / 2;
      halves.right[i] += delta / 2;
    } else {
      halves[piece.half][i] += delta;
    }
  }
  return { ...s, diff };
}

// How a change of `diff` is shared among the parts of a segment's pieces:
// [{ piece, i, p, delta }], or null if none can take it. Lower priorities take
// it first, each in proportion to its parts' shrink or stretch.
function shares(model, s, diff) {
  const parts = s.pieces.flatMap((piece) => model.parts[piece.i].map((part, p) => ({
    piece, i: piece.i, p, priority: part.priority,
    shrink: part.shrink * piece.f, stretch: part.stretch * piece.f, delta: 0,
  })));
  const share = (list, weights, amount) => {
    const deltas = proportional(weights, amount);
    if (!deltas) return false;
    list.forEach((part, n) => { part.delta += deltas[n]; });
    return true;
  };
  const byPriority = (amountOf) => {
    let remaining = diff;
    const priorities = [...new Set(parts.map((part) => part.priority))].sort((x, y) => x - y);
    for (const priority of priorities) {
      if (Math.abs(remaining) < EPSILON) break;
      const level = parts.filter((part) => part.priority === priority);
      const capacity = level.reduce((sum, part) => sum + amountOf(part), 0);
      const take = Math.sign(remaining) * Math.min(Math.abs(remaining), capacity);
      if (take !== 0 && share(level, level.map(amountOf), take)) remaining -= take;
    }
    return remaining;
  };

  // Expansions that gather (the Kashida modifier's Lengthen): the last of
  // them in the text takes all the segment's stretch, what it and everything
  // else might have taken. The line costs as if they hadn't.
  if (diff > 0) {
    let last = null;
    let lastChar = -Infinity;
    for (const part of parts) {
      const e = model.expansions[part.i];
      if (part.p !== 0 || !e.gather) continue;
      const char = model.items[e.after + 1]?.char ?? -1;
      if (char >= lastChar) [last, lastChar] = [part, char];
    }
    if (last) {
      last.delta = diff;
      return [last];
    }
  }

  if (diff < 0) {
    const remaining = byPriority((part) => part.shrink);
    // Past every shrink: only an overflowing line, set fully shrunk.
    if (Math.abs(remaining) > EPSILON) share(parts, parts.map((part) => part.shrink), remaining);
  } else if (s.stretch === Infinity) {
    // Infinite stretch is taken by the lowest priority that has it, shared by
    // natural width, or equally if those expansions have none
    // (letterspacing).
    const unlimited = parts.filter((part) => part.stretch === Infinity);
    const lowest = Math.min(...unlimited.map((part) => part.priority));
    const infinite = unlimited.filter((part) => part.priority === lowest);
    const natural = infinite.map((part) => model.expansions[part.i].natural * part.piece.f);
    const equal = infinite.map((part) => part.piece.f);
    if (!share(infinite, natural.some((w) => w > 0) ? natural : equal, diff)) return null;
  } else {
    const remaining = byPriority((part) => part.stretch);
    if (remaining > EPSILON) {
      // Past the stretch, as TeX's glue goes: the expansions that may
      // overstretch share the rest by their stretch, or by natural width if
      // they have none. Without any, it's shared by stretch regardless.
      // A wordless segment's "wordless" expansions share it the same way,
      // or by their units.
      const soft = parts.filter((part) => part.p === 0 && model.overstretch[part.i] === (s.wordless ? 2 : 1));
      const target = soft.length > 0 ? soft : parts;
      const stretch = target.map((part) => model.stretch[part.i] * part.piece.f);
      const natural = target.map((part) => (s.wordless ? wordlessWeight(model.expansions[part.i]) : model.expansions[part.i].natural) * part.piece.f);
      if (!share(target, stretch.some((w) => w > 0) ? stretch : natural, remaining)) return null;
    }
  }
  return parts.some((part) => part.delta !== 0) ? parts : null;
}

function proportional(weights, amount) {
  const total = weights.reduce((sum, w) => sum + w, 0);
  if (total <= 0) return null;
  return weights.map((w) => amount * w / total);
}

function layout(model, points, align, positions) {
  const { span, expansions } = model;
  const halves = { left: expansions.map(() => 0), right: expansions.map(() => 0) };
  const partDeltas = model.parts.map((list) => list.map(() => 0));
  const segments = [];
  const width = span.x1 - span.x0;

  let anchor; // a point and the x it goes to
  let unused; // span width the line leaves empty
  if (points.length === 0) {
    const whole = segment(model, model.start, model.end);
    const length = Math.max(Math.min(whole.natural, width), whole.natural - whole.shrink);
    segments.push(distribute(model, model.start, model.end, length - whole.natural, halves, partDeltas));
    const x0 = span.x0 + Math.min(Math.max(align, 0), 1) * Math.max(width - length, 0);
    anchor = { ...model.start, x: x0 };
    unused = Math.max(width - length, 0);
  } else {
    const first = points[0];
    const last = points[points.length - 1];
    let leftLength = 0;
    if (first.id !== "start") {
      const left = segment(model, model.start, first);
      const overflow = span.x0 - (first.x - left.natural);
      const s = distribute(model, model.start, first, -Math.max(0, Math.min(overflow, left.shrink)), halves, partDeltas);
      segments.push(s);
      leftLength = left.natural + s.diff;
    }
    for (let n = 1; n < points.length; n++) {
      const a = points[n - 1];
      const b = points[n];
      if (a.id === b.id) continue;
      const s = segment(model, a, b);
      segments.push(distribute(model, a, b, b.x - a.x - s.natural, halves, partDeltas));
    }
    let rightLength = 0;
    if (last.id !== "end") {
      const right = segment(model, last, model.end);
      const overflow = last.x + right.natural - span.x1;
      const s = distribute(model, last, model.end, -Math.max(0, Math.min(overflow, right.shrink)), halves, partDeltas);
      segments.push(s);
      rightLength = right.natural + s.diff;
    }
    anchor = first;
    unused = Math.max(first.x - leftLength - span.x0, 0) + Math.max(span.x1 - last.x - rightLength, 0);
  }

  if (!positions) return { xs: null, widths: null, parts: partDeltas, segments, unused };

  // Positions relative to the first item, then shifted onto the anchor.
  const { items, byAfter, inside } = model;
  const widths = expansions.map((e, i) => e.natural + halves.left[i] + halves.right[i]);
  const { xs: rel, starts } = walk(items, expansions, byAfter, inside, (e) => widths[e]);
  const centerOf = (e) => starts[e] + expansions[e].natural / 2 + halves.left[e];

  // Where the anchor point ended up, relative to the first item.
  let anchorX = 0;
  if (anchor.at === "expansion") anchorX = centerOf(anchor.expansion);
  else if (anchor.at === "item") {
    anchorX = anchor.within >= 0 ? centerOf(anchor.within) : rel[anchor.item] + items[anchor.item].width / 2;
  } else if (anchor.id === "end") {
    const lastVisible = items.findLastIndex((item) => !item.isSpace);
    if (lastVisible >= 0) {
      const e = inside[lastVisible];
      anchorX = e >= 0 ? starts[e] + widths[e] : rel[lastVisible] + items[lastVisible].width;
    }
  }

  const shift = anchor.x - anchorX;
  return { xs: rel.map((value) => value + shift), widths, parts: partDeltas, segments, unused };
}
