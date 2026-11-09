// The fast path (plan-performance.md, 5.1, 5.2): a tentative line's cost,
// fitness and whether it fits, worked out from per-paragraph arrays without
// building the line or calling the solver. Only for a stack whose effect on
// a line the engine knows: each modifier's glue, align and pins replaced by
// what its fast(params) declares, and no hook that reads or changes the line
// otherwise. The paragraph composer evaluates a few thousand tentative lines
// a paragraph and chooses a few dozen; only those are built (engine.js),
// and positioned here too, without the solver's model and pin checks.
//
// A tentative line's sums are differences of running totals, so its cost
// may differ from the solver's in its last bits (plan-performance.md 7.2),
// which can flip a choice between lines that cost the same. A chosen line's
// positions and cost are the solver's bit for bit: worked out from its own
// sums, in the order makeLine (engine.js) and solve (solver.js) take them.
// options.checkFast compares both with the solver's.
//
// A modifier's declaration, fast(params) → effect or null (null: not this
// time, the general path):
//   limits: true       its glue applies every expansion's limits (applyLimits)
//   overstretch: true  and lets word spaces stretch past them
//   kashida: ems       and gives kashida that limit, in ems of its letter's
//                      size, over the paragraph's (Justify's Kashida); 0: not
//   pins: "edges"      its pins hold the line's start at the span's start and
//                      its end at its end, as one group, preferred
//   lastLine: "pins"   on the last line too; "align" (or left out): the last
//                      line gets no pins
//   align: a           its align is a on every line (0 start, 1 end)
// A declared effect with nothing in it is a modifier whose glue, align and
// pins don't change what a line costs. Align never does: it only places a
// line no pin holds, and a chosen line is built with its align hooks, so a
// modifier that only aligns, whatever it reads, declares {}.

import { DROPPED_PENALTY, badness, fitnessOf, raggedCost } from "./solver.js";
import { isJoiningScript } from "./scripts.js";

const EPSILON = 1e-6;

// Hooks a declaration stands in for, and hooks that always need the line.
const DECLARED_HOOKS = ["glue", "align", "pins"];
const LINE_HOOKS = ["fitsLine", "lineSpan", "lineStart", "lineEnd"];

// The stack's effect on its lines, or null if the engine can't work it out:
// a modifier with a hook it can't read, a declaration of null, or more than
// one modifier that pins. Later kashida limits win, as later glue does; the
// earliest align wins, as in evaluateLine.
export function fastEffect(stack) {
  const effect = { limits: false, overstretch: false, kashida: 0, pins: null, lastLine: "align", align: undefined };
  for (const { modifier, params } of stack) {
    if (LINE_HOOKS.some((name) => modifier[name])) return null;
    if (typeof modifier.fast !== "function") {
      if (DECLARED_HOOKS.some((name) => modifier[name])) return null;
      continue;
    }
    const declared = modifier.fast(params);
    if (!declared) return null;
    if (declared.limits) effect.limits = true;
    if (declared.overstretch) effect.overstretch = true;
    if (declared.kashida > 0) effect.kashida = declared.kashida;
    if (declared.pins) {
      if (declared.pins !== "edges" || effect.pins) return null;
      effect.pins = declared.pins;
      effect.lastLine = declared.lastLine === "pins" ? "pins" : "align";
    }
    if (effect.align === undefined && declared.align !== undefined) effect.align = declared.align;
  }
  return effect;
}

// One expansion's natural width, and its shrink and stretch as the solver's
// model has them (modelOf): each part's clamped to 0 and, in an expansion
// holding items, the shrink to what's left of its natural width, summed.
function partsOf(natural, count, parts) {
  let room = count > 0 ? Math.max(natural, 0) : Infinity;
  let shrink = 0;
  let stretch = 0;
  for (const part of parts) {
    const s = Math.min(Math.max(part.shrink ?? 0, 0), room);
    room -= s;
    shrink += s;
    stretch += Math.max(part.stretch ?? 0, 0);
  }
  return { natural, shrink, stretch };
}

// The paragraph's arrays, and measure(i, candidate, width, isLastLine) → {
// cost, fitness, feasible, dropped, ascent, leading } for the line from item i
// to the candidate in a span `width` wide, or null for a line the general
// path must evaluate: one whose text runs both ways, or that the arithmetic
// here can't be sure of. setting: { items, style, spaceWidth, kashidaAt,
// levels, level, letters, glyphs } as the engine has them; letters and glyphs
// whether the paragraph has letter-spacing and glyph expansions.
export function fastLines(setting, effect) {
  const { items, style, spaceWidth, kashidaAt, levels, level, letters, glyphs } = setting;
  const n = items.length;
  const { limits } = effect;

  // Each expansion's values, as makeLine makes them and the declared glue
  // changes them.
  const letterOf = (a, b) => {
    if (a.isSpace || b.isSpace || b.width === 0 || (a.char === b.char && b.char >= 0)) return null;
    if (a.kind === "box" || b.kind === "box") return null;
    if (isJoiningScript(a.script) && isJoiningScript(b.script)) return null;
    const { min, desired, max } = style.letterSpacing;
    const unit = spaceWidth(a);
    const part = limits ? { shrink: Math.max(desired - min, 0) * unit, stretch: Math.max(max - desired, 0) * unit } : {};
    return partsOf(desired * unit, 0, [part]);
  };
  const glyphOf = (item) => {
    if (item.isSpace || item.width === 0 || item.kind === "box") return null;
    const { min, desired, max } = style.glyphScaling;
    const range = item.widthRange ?? { min: item.width, max: item.width };
    const parts = limits ? [
      { shrink: Math.max(item.width - range.min, 0) * desired, stretch: Math.max(range.max - item.width, 0) * desired },
      { shrink: range.min * Math.max(desired - min, 0), stretch: range.max * Math.max(max - desired, 0) },
    ] : [{}, {}];
    return { ...partsOf(item.width * desired, 1, parts), width: item.width };
  };

  const width = new Float64Array(n);
  const space = new Uint8Array(n);
  const ascent = new Float64Array(n);
  const leading = new Float64Array(n);
  // Before item p, how many items there are in text that runs against the
  // paragraph (a level above its own).
  const against = new Int32Array(n + 1);
  items.forEach((item, p) => {
    width[p] = item.width;
    space[p] = item.isSpace ? 1 : 0;
    ascent[p] = item.ascent;
    leading[p] = item.leading;
    against[p + 1] = against[p] + (levels && item.char >= 0 && levels[item.char] > level ? 1 : 0);
  });

  // A run of word spaces starting at p: where it ends (its last item), and
  // its expansion (wordSpaces in engine.js), in its own arrays.
  const runEnd = new Int32Array(n).fill(-1);
  const runNatural = new Float64Array(n);
  const runShrink = new Float64Array(n);
  const runStretch = new Float64Array(n);
  const { min: wordMin, desired: words, max: wordMax } = style.wordSpacing;
  for (let p = 0; p < n; p++) {
    if (!space[p] || (p > 0 && space[p - 1])) continue;
    let end = p;
    while (end + 1 < n && space[end + 1]) end++;
    let sum = 0;
    for (let k = p; k <= end; k++) sum += width[k];
    const natural = sum * words;
    const unit = words > 0 ? natural / words : 0;
    const e = partsOf(natural, end - p + 1, [limits
      ? { shrink: unit * Math.max(words - wordMin, 0), stretch: unit * Math.max(wordMax - words, 0) } : {}]);
    runEnd[p] = end;
    runNatural[p] = e.natural;
    runShrink[p] = e.shrink;
    runStretch[p] = e.stretch;
  }

  // Letter spacing between p and p + 1, each glyph's own expansion, and a
  // kashida before p: NaN where there's none.
  const letterNatural = new Float64Array(n).fill(NaN);
  const letterShrink = new Float64Array(n);
  const letterStretch = new Float64Array(n);
  if (letters) {
    for (let p = 0; p + 1 < n; p++) {
      const e = letterOf(items[p], items[p + 1]);
      if (!e) continue;
      letterNatural[p] = e.natural;
      letterShrink[p] = e.shrink;
      letterStretch[p] = e.stretch;
    }
  }
  const glyphNatural = new Float64Array(n).fill(NaN);
  const glyphShrink = new Float64Array(n);
  const glyphStretch = new Float64Array(n);
  if (glyphs) {
    items.forEach((item, p) => {
      const e = glyphOf(item);
      if (!e) return;
      glyphNatural[p] = e.natural;
      glyphShrink[p] = e.shrink;
      glyphStretch[p] = e.stretch;
    });
  }
  const kashidaStretch = new Float64Array(n).fill(NaN);
  for (const p of kashidaAt) {
    const size = items[p].size;
    const stretch = !limits ? 0
      : effect.kashida > 0 && size > 0 ? effect.kashida * size
      : style.kashida.enabled ? style.kashida.max * size : 0;
    kashidaStretch[p] = partsOf(0, 0, [{ shrink: 0, stretch }]).stretch;
  }

  // Running totals by item, so a line's sums are differences (7.2): before
  // item p, the items' natural widths (a glyph's expansion's in place of
  // its width); the word-space runs starting before p, their widths,
  // naturals, shrink, stretch and count; the glyphs' naturals, shrink and
  // stretch; the letter gaps after items before p; the kashidas before
  // items before p.
  const total = () => new Float64Array(n + 1);
  const base = total();
  const runWidth = total();
  const runNaturals = total();
  const runShrinks = total();
  const runStretches = total();
  const runCount = new Int32Array(n + 1);
  const glyphNaturals = total();
  const glyphShrinks = total();
  const glyphStretches = total();
  const letterNaturals = total();
  const letterShrinks = total();
  const letterStretches = total();
  const kashidaStretches = total();
  for (let p = 0; p < n; p++) {
    const glyph = !Number.isNaN(glyphNatural[p]);
    const letter = !Number.isNaN(letterNatural[p]);
    const run = runEnd[p] >= 0;
    let runSum = 0;
    if (run) for (let k = p; k <= runEnd[p]; k++) runSum += width[k];
    base[p + 1] = base[p] + (glyph ? glyphNatural[p] : width[p]);
    runWidth[p + 1] = runWidth[p] + runSum;
    runNaturals[p + 1] = runNaturals[p] + (run ? runNatural[p] : 0);
    runShrinks[p + 1] = runShrinks[p] + (run ? runShrink[p] : 0);
    runStretches[p + 1] = runStretches[p] + (run ? runStretch[p] : 0);
    runCount[p + 1] = runCount[p] + (run ? 1 : 0);
    glyphNaturals[p + 1] = glyphNaturals[p] + (glyph ? glyphNatural[p] : 0);
    glyphShrinks[p + 1] = glyphShrinks[p] + (glyph ? glyphShrink[p] : 0);
    glyphStretches[p + 1] = glyphStretches[p] + (glyph ? glyphStretch[p] : 0);
    letterNaturals[p + 1] = letterNaturals[p] + (letter ? letterNatural[p] : 0);
    letterShrinks[p + 1] = letterShrinks[p] + (letter ? letterShrink[p] : 0);
    letterStretches[p + 1] = letterStretches[p] + (letter ? letterStretch[p] : 0);
    kashidaStretches[p + 1] = kashidaStretches[p] + (Number.isNaN(kashidaStretch[p]) ? 0 : kashidaStretch[p]);
  }
  // The first visible item from p on (n if none), and one past the last
  // visible item before e (0 if none).
  const firstVisible = new Int32Array(n + 1).fill(n);
  for (let p = n - 1; p >= 0; p--) firstVisible[p] = space[p] ? firstVisible[p + 1] : p;
  const visibleEnd = new Int32Array(n + 1);
  for (let p = 0; p < n; p++) visibleEnd[p + 1] = space[p] ? visibleEnd[p] : p + 1;
  // The greatest ascent and leading over any range of items (sparse tables).
  const highest = (values) => {
    const tables = [values];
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
  const between = (sums, from, to) => (to > from ? sums[to] - sums[from] : 0);

  // What a candidate adds after the paragraph's items (a hyphen): its items'
  // widths, heights and expansions, by candidate.
  const tails = new Map();
  const tailOf = (candidate) => {
    if (tails.has(candidate)) return tails.get(candidate);
    const { pre, end } = candidate;
    let tail = null;
    if (pre.every((item) => !item.isSpace) && !(pre.length > 0 && space[end - 1])) {
      const all = [items[end - 1], ...pre];
      tail = { natural: 0, glue: 0, shrink: 0, stretch: 0, ascent: -Infinity, leading: -Infinity };
      for (const item of pre) {
        tail.natural += item.width;
        tail.ascent = Math.max(tail.ascent, item.ascent);
        tail.leading = Math.max(tail.leading, item.leading);
      }
      const expansions = [
        ...(letters ? pre.map((item, k) => letterOf(all[k], item)).filter(Boolean) : []),
        ...(glyphs ? pre.map(glyphOf).filter(Boolean) : []),
      ];
      for (const e of expansions) {
        tail.natural += e.natural - (e.width ?? 0);
        tail.glue += e.natural;
        tail.shrink += e.shrink;
        tail.stretch += e.stretch;
      }
    }
    tails.set(candidate, tail);
    return tail;
  };

  // A line's cost from its sums, as solve works it out for the whole line
  // as one segment: pinned at both ends if its pins are met, else as a line
  // no pin holds. Its sums here come from the running totals, so they may
  // differ from the solver's in their last bits; a chosen line's cost is
  // worked out again from its own (layoutWhole).
  const measure = (i, candidate, spanWidth, isLastLine) => {
    const { end } = candidate;
    if (end <= i || against[end] - against[i] > 0) return null;
    const tail = candidate.pre.length > 0 ? tailOf(candidate) : null;
    if (candidate.pre.length > 0 && !tail) return null;

    // The first and last visible items; word spaces between them.
    const first = Math.min(firstVisible[i], end);
    const visible = Math.max(visibleEnd[end], i);
    const last = tail ? end : visible; // spaces before a hyphen are inside the line
    const runs = [first + 1, last];
    const spaceNatural = between(runNaturals, ...runs);
    const spaceStretch = between(runStretches, ...runs);
    const natural = between(base, i, last) - between(runWidth, ...runs) + spaceNatural
      + (letters ? between(letterNaturals, i, end - 1) : 0) + (tail ? tail.natural : 0);
    const glue = spaceNatural + between(letterNaturals, i, end - 1) + between(glyphNaturals, i, end) + (tail ? tail.glue : 0);
    const shrink = between(runShrinks, ...runs) + between(letterShrinks, i, end - 1) + between(glyphShrinks, i, end)
      + (tail ? tail.shrink : 0);
    const stretch = spaceStretch + between(letterStretches, i, end - 1) + between(glyphStretches, i, end)
      + between(kashidaStretches, i + 1, last) + (tail ? tail.stretch : 0);
    const soft = effect.overstretch && between(runCount, ...runs) > 0;
    const decided = decide({ natural, glue, shrink, stretch, soft }, spanWidth, pinned(isLastLine));
    // Stretch past the limits that nothing can take: the solver gives up
    // on it (shares) in a way not worth working out here.
    if (decided.held && decided.diff >= EPSILON && soft && !(spaceStretch > 0) && !(spaceNatural > 0)) return null;
    return {
      cost: costOf(decided, decided.diff, spanWidth, isLastLine), fitness: fitnessOf([decided.segment(decided.diff)]),
      feasible: decided.feasible, dropped: decided.dropped,
      ascent: Math.max(ascentOver(i, end), tail ? tail.ascent : -Infinity),
      leading: Math.max(leadingOver(i, end), tail ? tail.leading : -Infinity),
    };
  };

  // Whether a line's pins apply: the declared edges, but on the last line
  // only if declared so.
  const pinned = (isLastLine) => effect.pins !== null && !(isLastLine && effect.lastLine !== "pins");

  // A chosen line's solution (5.2), built, with its glue and align applied:
  // positioned and costed as solve would, from its own sums in the solver's
  // order, so bit for bit.
  const solution = (line, { isLastLine }) => {
    const spanWidth = line.span.x1 - line.span.x0;
    const { xs, widths, parts, decided, shared } = layoutWhole(line, pinned(isLastLine));
    const diff = shared ? decided.diff : 0;
    return {
      feasible: decided.feasible, xs, widths, parts,
      kept: decided.held ? [{ at: "start", x: line.span.x0 }, { at: "end", x: line.span.x1 }] : [],
      dropped: decided.dropped ? [{ at: "start", id: "start" }, { at: "end", id: "end" }] : [],
      cost: { total: costOf(decided, diff, spanWidth, isLastLine) }, fitness: fitnessOf([decided.segment(diff)]),
    };
  };

  return { measure, solution };
}

// What solve decides for a line set as one segment, from its sums:
// whether it fits its span (feasible), whether its edge pins are held or
// dropped, how far its expansions go (diff: stretch above 0) and the room it
// leaves. segment(diff) is the segment for badness and fitness, diff 0 if
// it's within EPSILON.
function decide({ natural, glue, shrink, stretch, soft }, spanWidth, pinned) {
  const feasible = natural - shrink <= spanWidth + EPSILON;
  let held = false;
  let dropped = false;
  let diff;
  let unused = 0;
  if (feasible && pinned) {
    const longest = soft ? Infinity : natural + stretch;
    if (spanWidth < natural - shrink - EPSILON || spanWidth > longest + EPSILON) dropped = true;
    else held = true;
  }
  let length = null;
  if (held) {
    diff = spanWidth - natural;
  } else {
    length = Math.max(Math.min(natural, spanWidth), natural - shrink);
    diff = length - natural;
    unused = Math.max(spanWidth - length, 0);
  }
  return {
    feasible, held, dropped, diff, unused, length,
    segment: (d) => ({ glue, shrink, stretch, diff: Math.abs(d) < EPSILON ? 0 : d }),
  };
}

// A decided line's cost, with its expansions gone `diff` (0 if the solver
// couldn't share it out).
function costOf(decided, diff, spanWidth, isLastLine) {
  const ragged = isLastLine || spanWidth <= 0 ? 0 : raggedCost(decided.unused, spanWidth, undefined, undefined);
  return badness(decided.segment(diff)) + ragged + (decided.dropped ? DROPPED_PENALTY : 0);
}

// The positions of a line set as one segment from its start to its end, as
// solve's layout sets it (solver.js): held, pinned at the span's two edges;
// otherwise, as a line no pin holds, at line.align. Each step is the
// solver's, in its order, so the positions are its own bit for bit:
// modelOf's parts, segment's sums, distribute and shares, walk and spread.
// Parts are kept flat, expansion by expansion, part by part.
function layoutWhole(line, pinned) {
  const { items, expansions, span } = line;
  const count = expansions.length;
  const first = new Int32Array(count + 1); // each expansion's first part
  for (let i = 0; i < count; i++) first[i + 1] = first[i] + 1 + (expansions[i].more?.length ?? 0);
  const total = first[count];
  const owner = new Int32Array(total);
  const priority = new Float64Array(total);
  const partShrink = new Float64Array(total);
  const partStretch = new Float64Array(total);
  const stretchOf = new Float64Array(count);
  let glue = 0;
  let shrink = 0;
  let stretch = 0;
  for (let i = 0; i < count; i++) {
    const e = expansions[i];
    let room = e.count > 0 ? Math.max(e.natural, 0) : Infinity;
    let shrinkOf = 0;
    let k = first[i];
    const add = (part) => {
      const s = Math.min(Math.max(part.shrink ?? 0, 0), room);
      room -= s;
      owner[k] = i;
      priority[k] = part.priority ?? 0;
      partShrink[k] = s;
      partStretch[k] = Math.max(part.stretch ?? 0, 0);
      shrinkOf += s;
      stretchOf[i] += partStretch[k];
      k++;
    };
    add({ priority: e.priority, shrink: e.shrink, stretch: e.stretch });
    for (const part of e.more ?? []) add(part);
    glue += e.natural;
    shrink += shrinkOf;
    stretch += stretchOf[i];
  }
  const natural = line.naturalWidth - 0;
  const width = span.x1 - span.x0;
  const soft = expansions.some((e) => e.overstretch);
  const decided = decide({ natural, glue, shrink, stretch, soft }, width, pinned);
  const { diff } = decided;
  const x0 = decided.held ? span.x0
    : span.x0 + Math.min(Math.max(line.align ?? 0, 0), 1) * Math.max(width - decided.length, 0);

  // distribute and shares.
  const left = new Float64Array(count);
  const right = new Float64Array(count);
  const deltas = new Float64Array(total);
  const shared = Math.abs(diff) >= EPSILON
    && sharesOf({ expansions, first, owner, priority, partShrink, partStretch, stretchOf, stretch }, diff);
  {
    if (shared) {
      for (let k = 0; k < total; k++) {
        const delta = shared[k];
        deltas[k] += delta;
        left[owner[k]] += delta / 2;
        right[owner[k]] += delta / 2;
      }
    }
  }
  const widths = new Float64Array(count);
  for (let i = 0; i < count; i++) widths[i] = expansions[i].natural + left[i] + right[i];

  // walk, from 0 at the line's first item, then shifted onto the start:
  // expansions after each item, those holding fewer items first, else in
  // their order (a stable sort, by buckets).
  const bucket = new Int32Array(items.length + 2); // where those after item k - 1 start in order
  for (let i = 0; i < count; i++) bucket[expansions[i].after + 2]++;
  for (let b = 1; b < bucket.length; b++) bucket[b] += bucket[b - 1];
  const order = new Int32Array(count);
  const fill = bucket.slice();
  for (let i = 0; i < count; i++) order[fill[expansions[i].after + 1]++] = i;
  for (let b = 0; b + 1 < bucket.length; b++) {
    for (let m = bucket[b] + 1; m < bucket[b + 1]; m++) {
      const i = order[m];
      let n = m;
      for (; n > bucket[b] && expansions[order[n - 1]].count > expansions[i].count; n--) order[n] = order[n - 1];
      order[n] = i;
    }
  }
  const inside = new Int32Array(items.length).fill(-1);
  for (let i = 0; i < count; i++) {
    const e = expansions[i];
    for (let j = 1; j <= e.count; j++) inside[e.after + j] = i;
  }
  const xs = new Float64Array(items.length);
  let x = 0;
  let next = 0;
  for (let k = -1; k < items.length; k++) {
    if (k >= 0 && inside[k] < 0) {
      xs[k] = x;
      x += items[k].width;
    }
    for (; next < count && expansions[order[next]].after === k; next++) {
      const i = order[next];
      const { after, count: holds } = expansions[i];
      let sum = 0;
      for (let j = 1; j <= holds; j++) sum += items[after + j].width;
      for (let j = 1; j <= holds; j++) {
        xs[after + j] = x;
        x += sum > 0 ? widths[i] * items[after + j].width / sum : widths[i] / holds;
      }
      if (holds === 0) x += widths[i];
    }
  }
  const shift = x0 - 0;
  for (let k = 0; k < items.length; k++) xs[k] += shift;
  const parts = [];
  for (let i = 0; i < count; i++) parts.push(deltas.subarray(first[i], first[i + 1]));
  return { xs, widths, parts, decided, shared: Boolean(shared) };
}

// shares (solver.js) for the whole line: how `diff` is shared among the
// expansions' parts, a delta for each part, or null if none can take it.
// Lower priorities first, each level in proportion to its parts' shrink or
// stretch; past them, as solve goes past them.
function sharesOf({ expansions, owner, priority, partShrink, partStretch, stretchOf, stretch }, diff) {
  const total = owner.length;
  const delta = new Float64Array(total);
  // Shares amount among the parts `within` marks (all if null), by weight;
  // false if their weights come to nothing.
  const share = (within, weight, amount) => {
    let sum = 0;
    for (let k = 0; k < total; k++) if (!within || within[k]) sum += weight[k];
    if (sum <= 0) return false;
    for (let k = 0; k < total; k++) if (!within || within[k]) delta[k] += amount * weight[k] / sum;
    return true;
  };
  const byPriority = (amount) => {
    let remaining = diff;
    const priorities = [];
    for (let k = 0; k < total; k++) if (!priorities.includes(priority[k])) priorities.push(priority[k]);
    priorities.sort((a, b) => a - b);
    const level = new Uint8Array(total);
    for (const value of priorities) {
      if (Math.abs(remaining) < EPSILON) break;
      let capacity = 0;
      for (let k = 0; k < total; k++) {
        level[k] = priority[k] === value ? 1 : 0;
        if (level[k]) capacity += amount[k];
      }
      const take = Math.sign(remaining) * Math.min(Math.abs(remaining), capacity);
      if (take !== 0 && share(level, amount, take)) remaining -= take;
    }
    return remaining;
  };
  const natural = new Float64Array(total);
  for (let k = 0; k < total; k++) natural[k] = expansions[owner[k]].natural * 1;
  // Whether a mask marks any part whose weight is above 0.
  const anyAbove = (within, weight) => {
    for (let k = 0; k < total; k++) if ((!within || within[k]) && weight[k] > 0) return true;
    return false;
  };
  if (diff < 0) {
    const remaining = byPriority(partShrink);
    if (Math.abs(remaining) > EPSILON) share(null, partShrink, remaining);
  } else if (stretch === Infinity) {
    const infinite = new Uint8Array(total);
    for (let k = 0; k < total; k++) infinite[k] = partStretch[k] === Infinity ? 1 : 0;
    if (!share(infinite, anyAbove(infinite, natural) ? natural : new Float64Array(total).fill(1), diff)) return null;
  } else {
    const remaining = byPriority(partStretch);
    if (remaining > EPSILON) {
      // Each expansion's first part, if it may overstretch; else every part.
      let soft = new Uint8Array(total);
      let anySoft = false;
      for (let k = 0; k < total; k++) {
        soft[k] = (k === 0 || owner[k - 1] !== owner[k]) && expansions[owner[k]].overstretch ? 1 : 0;
        if (soft[k]) anySoft = true;
      }
      if (!anySoft) soft = null;
      const weight = new Float64Array(total);
      for (let k = 0; k < total; k++) weight[k] = stretchOf[owner[k]] * 1;
      if (!share(soft, anyAbove(soft, weight) ? weight : natural, remaining)) return null;
    }
  }
  for (let k = 0; k < total; k++) if (delta[k] !== 0) return delta;
  return null;
}
