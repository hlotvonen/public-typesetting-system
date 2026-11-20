// Tried lines measured from totals (plan-performance.md 5.1, 5.8): a line's
// cost, fitness and whether it fits, worked out from per-paragraph running
// totals of what the stack's glue made of each expansion, without building
// the line or calling the solver. The paragraph composer tries a few
// thousand lines a paragraph and chooses a few dozen; only those are built
// (engine.js) and set by the solver.
//
// Each expansion the paragraph's items make (a run of word spaces, a letter
// gap, a glyph, a kashida) is glued once, as a built line's are, and its
// values go in a slot: 2p for the gap before item p (letter spacing after
// item p - 1, a kashida before p), 2p + 1 for item p (its glyph's expansion,
// or a run of word spaces starting there). Slots are in the order of the
// solver's keys, so a line's expansions are a range of slots, and so are
// those before an anchor on it.
//
// A line's sums are differences of running totals, so its cost may differ
// from the solver's in its last bits (7.2), which can flip a choice between
// lines that cost the same. options.checkFast compares both.

import { DROPPED_PENALTY, capOf, fitnessOf, glueOf, limitOf, longestOf, raggedCost, wordlessWeight } from "./solver.js";

const EPSILON = 1e-6;

// What a range of expansions adds up to: natural widths, the widths of the
// items they hold, shrink and stretch as the solver's model has them (each
// part's clamped to 0 and, in an expansion holding items, the shrink to
// what's left of its natural width: modelOf), how many stretch without limit
// (left out of stretch), how many may overstretch and their natural widths,
// the weights of those that may only on a segment without a word space
// ("wordless", solver.js) and how many word spaces,
// shrink and stretch as glue left them, which hooks see (light lines,
// engine.js), and the shrink of parts before a priority (setting.early:
// word spaces', which shrink before a line drops punctuation's aki at its
// end).
class Sums {
  constructor() {
    this.natural = 0;
    this.held = 0;
    this.shrink = 0;
    this.stretch = 0;
    this.infinite = 0;
    this.fill = 0;
    this.soft = 0;
    this.softNatural = 0;
    this.wordless = 0;
    this.spaces = 0;
    this.spaceNatural = 0;
    this.spaceStretch = 0;
    this.softStretch = 0;
    this.rawShrink = 0;
    this.rawStretch = 0;
    this.early = 0;
  }

  // Adds f of other.
  add(other, f = 1) {
    this.natural += other.natural * f;
    this.held += other.held * f;
    this.shrink += other.shrink * f;
    this.stretch += other.stretch * f;
    this.infinite += other.infinite * f;
    this.fill += other.fill * f;
    this.soft += other.soft * f;
    this.softNatural += other.softNatural * f;
    this.wordless += other.wordless * f;
    this.spaces += other.spaces * f;
    this.spaceNatural += other.spaceNatural * f;
    this.spaceStretch += other.spaceStretch * f;
    this.softStretch += other.softStretch * f;
    this.rawShrink += other.rawShrink * f;
    this.rawStretch += other.rawStretch * f;
    this.early += other.early * f;
    return this;
  }
}
const FIELDS = 16;
const ZERO = Object.freeze(new Sums());

// One glued expansion's values; early, the priority the parts counted in
// values.early are below.
function valuesOf(e, held, early) {
  let room = e.count > 0 ? Math.max(e.natural, 0) : Infinity;
  const values = new Sums();
  values.natural = e.natural;
  values.held = held;
  let own = 0; // its finite stretch, for spaceStretch and softStretch
  const add = (part) => {
    const shrink = Math.min(Math.max(part.shrink ?? 0, 0), room);
    room -= shrink;
    values.shrink += shrink;
    if ((part.priority ?? 0) < early) values.early += shrink;
    const stretch = Math.max(part.stretch ?? 0, 0);
    if (stretch === Infinity) {
      values.infinite = 1;
      if (e.fill) values.fill = 1;
    } else {
      values.stretch += stretch;
      own += stretch;
    }
    values.rawShrink += part.shrink ?? 0;
    if (part.stretch !== Infinity) values.rawStretch += part.stretch ?? 0;
  };
  add(e);
  for (const part of e.more ?? []) add(part);
  if (e.overstretch === "wordless") values.wordless = wordlessWeight(e);
  else if (e.overstretch) {
    values.soft = 1;
    values.softNatural = e.natural;
    values.softStretch = own;
  }
  if (e.kind === "space" || e.kind === "sentence") {
    values.spaces = 1;
    values.spaceNatural = e.natural;
    values.spaceStretch = own;
  }
  return values;
}

// The paragraph's totals, and:
//   lineSums(i, candidate, isLastLine) → the line's sums, or null for one
//     the engine must build: text running both ways, a tab, a tail it can't
//     add, or a break inside a ligature;
//   anchor(sums, pin) → the point an anchor pin holds, undefined if the line
//     has none, null if two are too near equally near to tell;
//   solve(sums, groups, pointOf, rag, isLastLine, span, extra) → { cost, fitness, unused,
//     feasible, dropped }.
// setting: { items, text, levels, level, expansions, glue(e, isLastLine) →
//   the expansion glued, sameLast() whether the last line's glue is the
//   others', tailOf(candidate) → the expansions a candidate's added items
//   make with the line's last item, headTrim(first, i) → how much narrower
//   item first is starting a line from item i (punctuation's aki), early:
//   the priority below which parts' shrink is counted in sums.early }. A
//   candidate's edge.trim is how much narrower its line's last visible item
//   is. Both as makeLine (engine.js) makes them.
export function fastLines(setting) {
  const { items, text, levels, level, expansions, glue, sameLast, tailOf, headTrim = () => 0, early = -Infinity } = setting;
  const n = items.length;
  const slots = 2 * n + 1;
  const slotOf = (e) => 2 * (e.after + 1) + (e.count > 0 ? 1 : 0);
  const heldOf = (e) => {
    let held = 0;
    for (let j = 1; j <= e.count; j++) held += items[e.after + j].width;
    return held;
  };

  // Expansions by slot (in their order), and each one's values glued for a
  // line that isn't the last.
  const bySlot = Array.from({ length: slots }, () => []);
  for (const e of expansions) bySlot[slotOf(e)].push(e);
  const values = new Map(); // expansion → [not last, last]
  const valueOf = (e, isLastLine) => {
    let pair = values.get(e);
    if (!pair) values.set(e, (pair = [null, null]));
    const k = isLastLine && !sameLast() ? 1 : 0;
    pair[k] ??= valuesOf(glue(e, k === 1), heldOf(e), early);
    return pair[k];
  };
  // Running totals by slot, FIELDS to a slot, in Sums' order: for lines
  // that aren't the last, and, made when first asked for if glue differs
  // there, for the last. Both are totals, so lines whose glue is the same
  // either way cost exactly the same, as they do in the solver: a tie
  // between them isn't decided by rounding.
  const totalsOf = (isLastLine) => {
    const totals = new Float64Array((slots + 1) * FIELDS);
    for (let s = 0; s < slots; s++) {
      const sum = new Sums();
      for (const e of bySlot[s]) sum.add(valueOf(e, isLastLine));
      const at = s * FIELDS;
      const to = at + FIELDS;
      totals[to] = totals[at] + sum.natural;
      totals[to + 1] = totals[at + 1] + sum.held;
      totals[to + 2] = totals[at + 2] + sum.shrink;
      totals[to + 3] = totals[at + 3] + sum.stretch;
      totals[to + 4] = totals[at + 4] + sum.infinite;
      totals[to + 5] = totals[at + 5] + sum.soft;
      totals[to + 6] = totals[at + 6] + sum.softNatural;
      totals[to + 7] = totals[at + 7] + sum.rawShrink;
      totals[to + 8] = totals[at + 8] + sum.rawStretch;
      totals[to + 9] = totals[at + 9] + sum.early;
      totals[to + 10] = totals[at + 10] + sum.wordless;
      totals[to + 11] = totals[at + 11] + sum.spaces;
      totals[to + 12] = totals[at + 12] + sum.fill;
      totals[to + 13] = totals[at + 13] + sum.spaceNatural;
      totals[to + 14] = totals[at + 14] + sum.spaceStretch;
      totals[to + 15] = totals[at + 15] + sum.softStretch;
    }
    return totals;
  };
  const totals = totalsOf(false);
  let lastTotals = null;
  // What slots from s to t hold, for a line that is or isn't the last.
  const sumOf = (s, t, isLastLine) => {
    const sum = new Sums();
    if (t <= s) return sum;
    const from = !isLastLine || sameLast() ? totals : (lastTotals ??= totalsOf(true));
    const a = s * FIELDS;
    const b = t * FIELDS;
    sum.natural = from[b] - from[a];
    sum.held = from[b + 1] - from[a + 1];
    sum.shrink = from[b + 2] - from[a + 2];
    sum.stretch = from[b + 3] - from[a + 3];
    sum.infinite = from[b + 4] - from[a + 4];
    sum.soft = from[b + 5] - from[a + 5];
    sum.softNatural = from[b + 6] - from[a + 6];
    sum.rawShrink = from[b + 7] - from[a + 7];
    sum.rawStretch = from[b + 8] - from[a + 8];
    sum.early = from[b + 9] - from[a + 9];
    sum.wordless = from[b + 10] - from[a + 10];
    sum.fill = from[b + 12] - from[a + 12];
    sum.spaceNatural = from[b + 13] - from[a + 13];
    sum.spaceStretch = from[b + 14] - from[a + 14];
    sum.softStretch = from[b + 15] - from[a + 15];
    sum.spaces = from[b + 11] - from[a + 11];
    return sum;
  };
  // One slot's values, for half of it either side of an anchor on it.
  const slotValues = (s, isLastLine) => sumOf(s, s + 1, isLastLine);

  const width = new Float64Array(n + 1); // running total of the items' widths
  const space = new Uint8Array(n);
  const ascent = new Float64Array(n);
  const leading = new Float64Array(n);
  // Before item p, how many items there are in text that runs against the
  // paragraph (a level above its own).
  const against = new Int32Array(n + 1);
  items.forEach((item, p) => {
    width[p + 1] = width[p] + item.width;
    space[p] = item.isSpace ? 1 : 0;
    ascent[p] = item.ascent;
    leading[p] = item.leading;
    // A tab's width is the line's (setTabs in engine.js): a line with one is built too.
    against[p + 1] = against[p] + ((levels && item.char >= 0 && levels[item.char] > level) || item.kind === "tab" ? 1 : 0);
  });
  // The first visible item from p on (n if none), and one past the last
  // visible item before p (0 if none).
  const firstVisible = new Int32Array(n + 1).fill(n);
  for (let p = n - 1; p >= 0; p--) firstVisible[p] = space[p] ? firstVisible[p + 1] : p;
  const visibleEnd = new Int32Array(n + 1);
  for (let p = 0; p < n; p++) visibleEnd[p + 1] = space[p] ? visibleEnd[p] : p + 1;
  // The greatest ascent and leading over any range of items (sparse tables).
  const highest = (list) => {
    const tables = [list];
    for (let size = 2; size <= n; size *= 2) {
      const previous = tables[tables.length - 1];
      const table = new Float64Array(n - size + 1);
      for (let p = 0; p + size <= n; p++) table[p] = Math.max(previous[p], previous[p + size / 2]);
      tables.push(table);
    }
    return (from, to) => {
      const k = 31 - Math.clz32(to - from);
      return Math.max(tables[k][from], tables[k][to - (1 << k)]);
    };
  };
  const ascentOver = highest(ascent);
  const leadingOver = highest(leading);

  // What a candidate adds after the paragraph's items (a hyphen), as a tail:
  // its items' widths and heights, and its expansions' values. Null for one
  // that ends in spaces.
  const tails = [new Map(), new Map()];
  const tailFor = (candidate, isLastLine) => {
    const k = isLastLine && !sameLast() ? 1 : 0;
    if (tails[k].has(candidate)) return tails[k].get(candidate);
    const { pre, end } = candidate;
    let tail = null;
    if (pre.every((item) => !item.isSpace) && !(pre.length > 0 && space[end - 1])) {
      tail = { sums: new Sums(), items: 0, ascent: -Infinity, leading: -Infinity };
      for (const item of pre) {
        tail.items += item.width;
        tail.ascent = Math.max(tail.ascent, item.ascent);
        tail.leading = Math.max(tail.leading, item.leading);
      }
      for (const e of tailOf(candidate)) tail.sums.add(valuesOf(glue(e, k === 1), e.held, early));
    }
    tails[k].set(candidate, tail);
    return tail;
  };

  // A line from item i to the candidate, as sums: its first and last
  // visible items (last one past), its natural width, the totals of its
  // expansions (slots from), its height, and where its next line starts.
  const lineSums = (i, candidate, isLastLine) => {
    const { end } = candidate;
    // A break inside a ligature (candidate.post): its reshaped letters are
    // built, so pins by letter find them.
    if (end <= i || against[end] - against[i] > 0 || candidate.post) return null;
    const tail = candidate.pre.length > 0 ? tailFor(candidate, isLastLine) : null;
    if (candidate.pre.length > 0 && !tail) return null;
    const first = Math.min(firstVisible[i], end);
    const visible = Math.max(visibleEnd[end], i);
    const last = tail ? end : visible; // spaces before a hyphen are inside the line
    // Its first and last visible items made narrower; built, if either has an
    // expansion of its own, which would hold its whole width, or if the last
    // drops aki before it too (a middle dot's), whose gap then has none.
    const head = first < last ? headTrim(first, i) : 0;
    const trim = !tail && last > first ? candidate.edge?.trim ?? 0 : 0;
    if ((head > 0 && bySlot[2 * first + 1].length > 0) || (trim > 0 && bySlot[2 * last - 1].length > 0)) return null;
    if (trim > 0 && candidate.edge.before > 0) return null;
    const from = 2 * first + 1;
    const total = sumOf(from, Math.max(2 * last, from), isLastLine);
    let natural = width[last] - width[i] + total.natural - total.held - head - trim;
    if (tail) {
      natural += tail.items + tail.sums.natural - tail.sums.held;
      total.add(tail.sums);
    }
    return {
      i, end, first, last, from, natural, total, isLastLine, head, trim,
      ascent: Math.max(ascentOver(i, end), tail ? tail.ascent : -Infinity),
      leading: Math.max(leadingOver(i, end), tail ? tail.leading : -Infinity),
    };
  };

  // The items an anchor pin may hold, and the next one from p: word-space
  // runs, or each letter's items, made as pins ask for them.
  const anchors = new Map();
  const nextAnchor = (pin) => {
    const spaces = pin.at === "space";
    const letter = spaces ? "" : [...String(pin.letter ?? "")][0] ?? ""; // as anchoredOn's
    const key = spaces ? " " : `${pin.matchCase ? "=" : "~"}${letter}`;
    if (anchors.has(key)) return anchors.get(key);
    const normalize = (value) => (pin.matchCase ? value : value.toLowerCase());
    const target = normalize(letter);
    const next = new Int32Array(n + 1).fill(n);
    for (let p = n - 1; p >= 0; p--) {
      const anchor = spaces ? space[p] && (p === 0 || !space[p - 1]) && bySlot[2 * p + 1].length > 0
        : letter !== "" && !space[p] && items[p].char >= 0
          && normalize(text.slice(items[p].char, items[p].char + letter.length)) === target;
      next[p] = anchor ? p : next[p + 1];
    }
    anchors.set(key, next);
    return next;
  };

  // Where an anchor at item a is: its natural center from the line's first
  // item; with point, also the totals of the expansions before it, half of
  // its own.
  // An item's width on the line, and where it starts, less what's trimmed
  // off the line's first and last visible items (lineSums).
  const trimmedWidth = (sums, a) => width[a + 1] - width[a] - (a === sums.first ? sums.head : 0) - (a === sums.last - 1 ? sums.trim : 0);
  const trimmedBefore = (sums, a) => (a > sums.first ? sums.head : 0);
  const centerOf = (sums, a) => {
    const { i, from, isLastLine } = sums;
    const t = 2 * a + 1;
    if (isLastLine && !sameLast()) return pointAt(sums, a).pos;
    const s = from * FIELDS;
    const b = Math.max(t, from) * FIELDS;
    const own = bySlot[t].length > 0 ? totals[(t + 1) * FIELDS] - totals[t * FIELDS] : trimmedWidth(sums, a);
    return width[a] - width[i] - trimmedBefore(sums, a) + (totals[b] - totals[s]) - (totals[b + 1] - totals[s + 1]) + own / 2;
  };
  const pointAt = (sums, a) => {
    const { i, from, isLastLine } = sums;
    const t = 2 * a + 1;
    const before = sumOf(from, Math.max(t, from), isLastLine);
    const own = slotValues(t, isLastLine);
    const start = width[a] - width[i] - trimmedBefore(sums, a) + before.natural - before.held;
    const pos = start + (bySlot[t].length > 0 ? own.natural : trimmedWidth(sums, a)) / 2;
    return { id: t, key: t, pos, sums: before.add(own, 0.5) };
  };

  // The anchor a pin holds: of those on the line, the one whose natural
  // center is nearest the share pin.near of its natural width, the first of
  // equals.
  const anchor = (sums, pin) => {
    if (pin.at !== "space" && pin.at !== "letter") return undefined;
    const next = nextAnchor(pin);
    const spaces = pin.at === "space";
    const from = spaces ? sums.first + 1 : sums.i;
    const to = spaces ? sums.last : sums.end;
    const middle = sums.natural * Math.min(Math.max(Number(pin.near) || 0, 0), 1);
    let best = -1;
    let bestDistance = Infinity;
    let second = Infinity;
    for (let p = next[from]; p < to; p = next[p + 1]) {
      const distance = Math.abs(centerOf(sums, p) - middle);
      if (distance < bestDistance) {
        second = bestDistance;
        bestDistance = distance;
        best = p;
      } else if (distance < second) {
        second = distance;
      }
    }
    if (best < 0) return undefined;
    return second - bestDistance < 1e-9 ? null : pointAt(sums, best);
  };

  return { lineSums, anchor, solve: solveSums };
}

// solve (solver.js) for a line from its sums. groups are the pins hooks
// gave, as solve takes them; pointOf(pin) is an anchor pin as a point, {
// id, key, pos, sums }: its natural position and the totals of the
// expansions before it; null for a pin to nothing. rag: the line's
// ragZone, ragTarget and ragLastLine.
function solveSums(line, groups, pointOf, rag, isLastLine, span, extra = 0) {
  const width = span.x1 - span.x0;
  const whole = segmentOf(ZERO, line.total, line.natural);
  const ragged = (unused) => ((isLastLine && !rag.ragLastLine) || width <= 0 ? 0 : raggedCost(unused, width, rag.ragZone, rag.ragTarget, extra));

  // No pins, or the edges alone (Justify's): the line as one segment.
  const edges = edgesOf(groups);
  if (edges) {
    const feasible = whole.natural - whole.shrink <= width + EPSILON;
    let held = false;
    let dropped = false;
    if (feasible && edges.pinned) {
      const length = edges.end - edges.start;
      held = length >= whole.natural - whole.shrink - EPSILON && length <= longestOf(whole, edges.limit) + EPSILON
        && edges.start >= span.x0 - EPSILON && edges.end <= span.x1 + EPSILON;
      dropped = !held;
    }
    let segment;
    let unused;
    if (held) {
      segment = distributed(whole, edges.end - edges.start - whole.natural);
      unused = Math.max(edges.start - span.x0, 0) + Math.max(span.x1 - edges.end, 0);
    } else {
      const length = Math.max(Math.min(whole.natural, width), whole.natural - whole.shrink);
      segment = distributed(whole, length - whole.natural);
      unused = Math.max(width - length, 0);
    }
    const glue = Math.min(glueOf([segment], extra), held ? edges.cap : Infinity);
    return {
      feasible, cost: glue + ragged(unused) + (dropped ? edges.dropCost : 0), glue, fitness: fitnessOf([segment]), dropped, unused,
    };
  }

  // One required pin on an anchor, and maybe the edges (an axis's): as
  // below, without the lists.
  const axis = axisOf(groups);
  const held = axis && pointOf(axis.pin);
  if (held) {
    const x = axis.pin.x;
    const left = segmentOf(ZERO, held.sums, held.pos);
    const right = segmentOf(held.sums, line.total, line.natural - held.pos);
    const feasible = x - (left.natural - left.shrink) >= span.x0 - EPSILON && x + (right.natural - right.shrink) <= span.x1 + EPSILON;
    let edges = false;
    let dropped = false;
    if (feasible && axis.edges) {
      const fits = (s, length) => length >= s.natural - s.shrink - EPSILON && length <= longestOf(s, axis.edges.limit) + EPSILON;
      edges = fits(left, x - axis.edges.start) && fits(right, axis.edges.end - x)
        && axis.edges.start >= span.x0 - EPSILON && axis.edges.end <= span.x1 + EPSILON;
      dropped = !edges;
    }
    const segments = [];
    let unused;
    if (!feasible) {
      const length = Math.max(Math.min(whole.natural, width), whole.natural - whole.shrink);
      segments.push(distributed(whole, length - whole.natural));
      unused = Math.max(width - length, 0);
    } else if (edges) {
      const { start, end } = axis.edges;
      segments.push(distributed(left, x - start - left.natural), distributed(right, end - x - right.natural));
      unused = Math.max(start - 0 - span.x0, 0) + Math.max(span.x1 - end - 0, 0);
    } else {
      const sLeft = distributed(left, -Math.max(0, Math.min(span.x0 - (x - left.natural), left.shrink)));
      const sRight = distributed(right, -Math.max(0, Math.min(x + right.natural - span.x1, right.shrink)));
      segments.push(sLeft, sRight);
      const leftLength = left.natural + sLeft.diff;
      const rightLength = right.natural + sRight.diff;
      unused = Math.max(x - leftLength - span.x0, 0) + Math.max(span.x1 - x - rightLength, 0);
    }
    const glue = Math.min(glueOf(segments, extra), edges ? axis.edges.cap : Infinity);
    return {
      feasible, cost: glue + ragged(unused) + (dropped ? axis.edges.dropCost : 0), glue, fitness: fitnessOf(segments), dropped, unused,
    };
  }

  const start = { id: "start", key: -1, pos: 0, sums: ZERO };
  const end = { id: "end", key: Infinity, pos: line.natural, sums: line.total };
  // A group's required pins, or its preferred ones, as points, onto out.
  const points = (pins, required, out) => {
    for (const pin of pins) {
      if (Boolean(pin.required) !== required) continue;
      const point = pin.at === "start" ? start : pin.at === "end" ? end : pointOf(pin);
      if (point) out.push({ id: point.id, key: point.key, pos: point.pos, sums: point.sums, x: pin.x });
    }
    return out;
  };
  const segment = (a, b) => segmentOf(a.sums, b.sums, b.pos - a.pos);
  // In place, by key, then position: an insertion sort, as there are few.
  const sorted = (list) => {
    for (let k = 1; k < list.length; k++) {
      const point = list[k];
      let j = k;
      for (; j > 0 && (list[j - 1].key - point.key || list[j - 1].pos - point.pos) > 0; j--) list[j] = list[j - 1];
      list[j] = point;
    }
    return list;
  };
  const check = (list, limit = Infinity) => {
    if (list.length === 0) return whole.natural - whole.shrink <= width + EPSILON;
    for (let k = 1; k < list.length; k++) {
      const a = list[k - 1];
      const b = list[k];
      if (a.id === b.id) {
        if (Math.abs(a.x - b.x) > EPSILON) return false;
        continue;
      }
      const s = segment(a, b);
      const length = b.x - a.x;
      if (length < s.natural - s.shrink - EPSILON || length > longestOf(s, limit) + EPSILON) return false;
    }
    const first = list[0];
    const last = list[list.length - 1];
    const left = segment(start, first);
    const right = segment(last, end);
    return first.x - (left.natural - left.shrink) >= span.x0 - EPSILON
      && last.x + (right.natural - right.shrink) <= span.x1 + EPSILON;
  };

  let kept = [];
  for (const group of groups) points(group, true, kept);
  sorted(kept);
  let dropped = false;
  let droppedCost = 0;
  let cap = Infinity;
  const feasible = check(kept);
  if (feasible) {
    const preferred = [];
    for (const group of groups) {
      preferred.length = 0;
      points(group, false, preferred);
      if (preferred.length === 0) continue;
      const tried = sorted(kept.concat(preferred));
      if (!check(tried, limitOf(group))) {
        dropped = true;
        droppedCost += dropCostOf(group);
        continue;
      }
      cap = Math.min(cap, capOf(group));
      const before = kept.length;
      for (const point of preferred) {
        let isNew = true;
        for (let k = 0; k < before; k++) {
          if (kept[k].id === point.id && Math.abs(kept[k].x - point.x) <= EPSILON) {
            isNew = false;
            break;
          }
        }
        if (isNew) kept.push(point);
      }
      sorted(kept);
    }
  } else {
    kept = [];
  }

  // layout (solver.js), costs only.
  const segments = [];
  let unused;
  if (kept.length === 0) {
    const length = Math.max(Math.min(whole.natural, width), whole.natural - whole.shrink);
    segments.push(distributed(whole, length - whole.natural));
    unused = Math.max(width - length, 0);
  } else {
    const first = kept[0];
    const last = kept[kept.length - 1];
    let leftLength = 0;
    if (first.id !== "start") {
      const left = segment(start, first);
      const overflow = span.x0 - (first.x - left.natural);
      const s = distributed(left, -Math.max(0, Math.min(overflow, left.shrink)));
      segments.push(s);
      leftLength = left.natural + s.diff;
    }
    for (let k = 1; k < kept.length; k++) {
      const a = kept[k - 1];
      const b = kept[k];
      if (a.id === b.id) continue;
      const s = segment(a, b);
      segments.push(distributed(s, b.x - a.x - s.natural));
    }
    let rightLength = 0;
    if (last.id !== "end") {
      const right = segment(last, end);
      const overflow = last.x + right.natural - span.x1;
      const s = distributed(right, -Math.max(0, Math.min(overflow, right.shrink)));
      segments.push(s);
      rightLength = right.natural + s.diff;
    }
    unused = Math.max(first.x - leftLength - span.x0, 0) + Math.max(span.x1 - last.x - rightLength, 0);
  }

  const glue = Math.min(glueOf(segments, extra), cap);
  return { feasible, cost: glue + ragged(unused) + droppedCost, glue, fitness: fitnessOf(segments), dropped, unused };
}

// A segment from sums a to sums b, natural long, as solve's segment has it.
function segmentOf(a, b, natural) {
  const glue = b.natural - a.natural;
  const soft = b.soft - a.soft > 0;
  const wordless = b.wordless - a.wordless;
  const lone = !soft && !(b.spaces - a.spaces > EPSILON) && wordless > EPSILON; // half a space, beside a pin on it, counts
  return {
    natural, glue, shrink: b.shrink - a.shrink,
    stretch: b.infinite - a.infinite > 0 ? Infinity : b.stretch - a.stretch,
    soft: soft || lone, wordless: lone, over: lone ? wordless : glue, fill: b.fill - a.fill > 0,
    softNatural: lone ? wordless : b.softNatural - a.softNatural, diff: 0,
  };
}

// The groups, if they hold no pins (pinned false) or only one preferred
// group of the line's start and end, one of each: { pinned, start, end,
// dropCost, limit, cap } (solver.js). Null for any other pins.
function edgesOf(groups) {
  let edges = { pinned: false, start: 0, end: 0, dropCost: 0, limit: 0, cap: Infinity };
  for (const group of groups) {
    if (group.length === 0) continue;
    if (edges.pinned || group.length !== 2) return null;
    const [a, b] = group;
    if (a.required || b.required || a.at !== "start" || b.at !== "end") return null;
    edges = { pinned: true, start: a.x, end: b.x, dropCost: dropCostOf(group), limit: limitOf(group), cap: capOf(group) };
  }
  return edges;
}

// The groups, if they hold one required pin on an anchor (at "space" or
// "letter") and, besides, no pins but required ones or one preferred group
// of the line's start and end: { pin, edges } (edgesOf's, null if none).
// Null for any other pins.
function axisOf(groups) {
  let pin = null;
  let edges = null;
  for (const group of groups) {
    if (group.length === 0) continue;
    if (group.every((p) => p.required)) {
      for (const p of group) {
        if (pin || (p.at !== "space" && p.at !== "letter")) return null;
        pin = p;
      }
      continue;
    }
    if (edges || group.length !== 2) return null;
    const [a, b] = group;
    if (a.required || b.required || a.at !== "start" || b.at !== "end") return null;
    edges = { start: a.x, end: b.x, dropCost: dropCostOf(group), limit: limitOf(group), cap: capOf(group) };
  }
  return pin && { pin, edges };
}

// A segment gone `diff` (positive: stretch), as distribute leaves it: diff 0
// within EPSILON, or if nothing can take it (shares gives null): no shrink
// to shrink, or no stretch and nothing to share overstretch by.
function distributed(s, diff) {
  if (Math.abs(diff) < EPSILON) return s;
  if (diff < 0 ? !(s.shrink > 0) : !(s.stretch > 0) && !((s.soft ? s.softNatural : s.glue) > 0)) return s;
  s.diff = diff;
  return s;
}

// What dropping a group's preferred pins costs: the highest of their
// dropCosts, DROPPED_PENALTY for a pin without one (solver.js).
function dropCostOf(group) {
  let cost = 0;
  for (const pin of group) {
    if (!pin.required) cost = Math.max(cost, Number.isFinite(pin.dropCost) ? Math.max(pin.dropCost, 0) : DROPPED_PENALTY);
  }
  return cost;
}
