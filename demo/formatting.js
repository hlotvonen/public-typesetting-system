// The demo's local formatting, as InDesign keeps it: runs over the story's
// text (its paragraphs joined by newlines), none overlapping, in order, each
// { start, end, layout, paint, modifiers }: the engine's run attributes
// (layout), render.js's paint, and the ranged modifiers on it, each
// { id, params }. Text no run covers is plain. Pure functions: each returns
// new runs, normalized, the ones given unchanged.

const EMPTY = () => ({ layout: {}, paint: {}, modifiers: [] });

// Every attribute's value, or MIXED where the text has more than one.
export const MIXED = Symbol("mixed");

function copy(run) {
  return { start: run.start, end: run.end, layout: { ...run.layout }, paint: { ...run.paint }, modifiers: (run.modifiers ?? []).map((use) => ({ id: use.id, params: { ...use.params } })) };
}

const isPlain = (run) => Object.keys(run.layout).length === 0 && Object.keys(run.paint).length === 0 && run.modifiers.length === 0;

// What a run sets, for telling runs apart: its attributes in key order.
function contentKey(run) {
  const sorted = (object) => Object.keys(object).sort().map((key) => [key, object[key]]);
  return JSON.stringify([sorted(run.layout), sorted(run.paint), run.modifiers.map((use) => [use.id, sorted(use.params)])]);
}

// Runs in order, without plain ones, neighbors that set the same joined.
export function normalized(runs) {
  const out = [];
  for (const run of [...runs].sort((a, b) => a.start - b.start)) {
    if (run.end <= run.start || isPlain(run)) continue;
    const last = out[out.length - 1];
    if (last && last.end === run.start && contentKey(last) === contentKey(run)) last.end = run.end;
    else out.push(copy(run));
  }
  return out;
}

// The runs with the text from start to end changed: change(run) is given a
// copy of each piece there, plain text too, and changes its layout, paint or
// modifiers in place.
export function formatRange(runs, start, end, change) {
  if (!(end > start)) return runs;
  const out = [];
  let at = start;
  const changed = (run) => {
    change(run);
    return run;
  };
  for (const given of runs) {
    if (given.end <= start || given.start >= end) {
      out.push(copy(given));
      continue;
    }
    if (given.start < start) out.push({ ...copy(given), end: start });
    if (given.start > at) out.push(changed({ start: at, end: given.start, ...EMPTY() }));
    out.push(changed({ ...copy(given), start: Math.max(given.start, start), end: Math.min(given.end, end) }));
    if (given.end > end) out.push({ ...copy(given), start: end });
    at = Math.max(at, Math.min(given.end, end));
  }
  if (at < end) out.push(changed({ start: at, end, ...EMPTY() }));
  return normalized(out);
}

// An attribute set (value) or taken off (undefined) from start to end;
// group is "layout" or "paint".
export function setAttribute(runs, start, end, group, key, value) {
  return formatRange(runs, start, end, (run) => {
    if (value === undefined) delete run[group][key];
    else run[group][key] = value;
  });
}

// A modifier on the text from start to end, with params, over any it had;
// or, with params null, taken off.
export function setModifier(runs, start, end, id, params) {
  return formatRange(runs, start, end, (run) => {
    const at = run.modifiers.findIndex((use) => use.id === id);
    if (params === null) {
      if (at >= 0) run.modifiers.splice(at, 1);
    } else if (at >= 0) {
      run.modifiers[at] = { id, params: { ...params } };
    } else {
      run.modifiers.push({ id, params: { ...params } });
    }
  });
}

// One of a modifier's params set from start to end, the rest kept where
// the text has it, given (others) where it hasn't.
export function setModifierParam(runs, start, end, id, key, value, others) {
  return formatRange(runs, start, end, (run) => {
    let use = run.modifiers.find((each) => each.id === id);
    if (!use) {
      use = { id, params: { ...others } };
      run.modifiers.push(use);
    }
    use.params[key] = value;
  });
}

// The formatting of the text from start to end, as the Character panel
// shows a selection's: { layout, paint } with each attribute some text
// there has, its value, or MIXED; and modifiers, each { id, params,
// everywhere }, the params of the first text with it. An empty selection
// shows the character before it (the first, at the start).
export function formattingIn(runs, start, end) {
  if (!(end > start)) [start, end] = start > 0 ? [start - 1, start] : [0, 1];
  // The pieces of the text there: runs and the plain text between them.
  const pieces = [];
  let at = start;
  for (const run of runs) {
    if (run.end <= start || run.start >= end) continue;
    if (run.start > at) pieces.push(EMPTY());
    pieces.push(run);
    at = Math.max(at, run.end);
  }
  if (at < end || pieces.length === 0) pieces.push(EMPTY());
  const shown = { layout: {}, paint: {}, modifiers: [] };
  for (const group of ["layout", "paint"]) {
    const keys = new Set(pieces.flatMap((piece) => Object.keys(piece[group])));
    for (const key of keys) {
      const values = new Set(pieces.map((piece) => JSON.stringify(piece[group][key] ?? null)));
      shown[group][key] = values.size === 1 ? pieces[0][group][key] : MIXED;
    }
  }
  const ids = [...new Set(pieces.flatMap((piece) => piece.modifiers.map((use) => use.id)))];
  shown.modifiers = ids.map((id) => ({
    id,
    params: { ...pieces.flatMap((piece) => piece.modifiers).find((use) => use.id === id).params },
    everywhere: pieces.every((piece) => piece.modifiers.some((use) => use.id === id)),
  }));
  return shown;
}

// Where formatting changes at offset in text, a caret has two places, one
// in the formatting each side: null if it doesn't (the runs either side
// are the same, or both none; a paragraph's or the text's start or end is
// none), else the side text typed there takes unless the caret is put on
// the other: "before", the run before's, as InDesign's; "after", the run
// after's, when the text before has none, so a bracket typed before
// formatted text is in it. A direction pin (directionPin, which editing
// sets: pinDirections) doesn't count; the caret shows the direction itself.
export function boundaryAt(runs, text, offset) {
  const keyAt = (k) => {
    const run = k < 0 || k >= text.length || text[k] === "\n" ? null : runs.find((each) => each.start <= k && k < each.end);
    if (!run) return null;
    const { directionPin, ...layout } = run.layout;
    const rest = { ...run, layout };
    return isPlain(rest) ? null : contentKey(rest);
  };
  const [before, after] = [keyAt(offset - 1), keyAt(offset)];
  if (before === after) return null;
  return before === null ? "after" : "before";
}

// The runs after the story's text changed from old to text: the text
// between their common start and end was replaced. Text typed where
// nothing was taken out goes to the run before it or the one after,
// boundaryAt's side there, or hint.side if the caret was put on one (hint:
// { at, side }, where the caret was, which also says where text was typed
// in a run of the same letter); a new paragraph to the run before.
// Without a hint, not the one after if it might have been typed a
// character earlier (a space before " x"): which, the text can't tell.
// Text typed over a selection takes its first character's formatting;
// runs left empty go. A run that sets only a direction pin doesn't take
// text typed at its start or end.
export function followEdit(runs, old, text, hint = null) {
  if (old === text) return runs;
  const delta = text.length - old.length;
  let prefix = 0;
  let suffix = 0;
  const at = hint?.at;
  const typedAt = delta > 0 && Number.isInteger(at) && at >= 0 && at <= old.length
    && text.startsWith(old.slice(0, at)) && text.endsWith(old.slice(at)) && text.length === old.length + delta;
  if (typedAt) {
    prefix = at;
    suffix = old.length - at;
  } else {
    while (prefix < old.length && prefix < text.length && old[prefix] === text[prefix]) prefix++;
    while (suffix < old.length - prefix && suffix < text.length - prefix && old[old.length - 1 - suffix] === text[text.length - 1 - suffix]) suffix++;
  }
  const oldEnd = old.length - suffix; // the end of what was replaced
  const newEnd = text.length - suffix; // and of what replaced it
  const inserted = oldEnd === prefix;
  const typed = text.slice(prefix, newEnd);
  const side = (typedAt && hint.side) || boundaryAt(runs, old, prefix);
  const joinsAfter = inserted && side === "after" && !typed.includes("\n")
    && (typedAt || !(prefix > 0 && old[prefix - 1] === typed[typed.length - 1]));
  // A run that only sets a direction (directionPins) doesn't take typed
  // text either side.
  const moved = (k, pin = false, isEnd = false) => {
    if (k < prefix) return k;
    if (k === prefix && inserted && pin) return isEnd ? k : k + delta;
    if (k === prefix) return inserted && !joinsAfter ? k + delta : k;
    if (k < oldEnd) return newEnd;
    return k + delta;
  };
  const onlyDirection = (run) => Object.keys(run.layout).join() === "directionPin"
    && Object.keys(run.paint).length === 0 && (run.modifiers ?? []).length === 0;
  return normalized(runs.map((run) => {
    const pin = onlyDirection(run);
    return { ...copy(run), start: moved(run.start, pin), end: moved(run.end, pin, true) };
  }));
}

// The edit that turned old into text: { start, oldEnd, newEnd }, the text
// from start to oldEnd replaced by the text from start to newEnd; at, if
// given, where the caret was, for an insertion in a run of the same letter.
export function editOf(old, text, at = null) {
  const delta = text.length - old.length;
  if (delta > 0 && Number.isInteger(at) && at >= 0 && at <= old.length
    && text.slice(0, at) === old.slice(0, at) && text.slice(at + delta) === old.slice(at)) {
    return { start: at, oldEnd: at, newEnd: at + delta };
  }
  let prefix = 0;
  let suffix = 0;
  while (prefix < old.length && prefix < text.length && old[prefix] === text[prefix]) prefix++;
  while (suffix < old.length - prefix && suffix < text.length - prefix && old[old.length - 1 - suffix] === text[text.length - 1 - suffix]) suffix++;
  return { start: prefix, oldEnd: old.length - suffix, newEnd: text.length - suffix };
}

// A character's direction as set: the Character panel's characterDirection,
// else a pin editing set.
const directionSetAt = (runs, k) => {
  const layout = runs.find((run) => run.start <= k && k < run.end)?.layout;
  return layout?.characterDirection ?? layout?.directionPin ?? null;
};

// Each character's direction, "ltr" or "rtl", in source from from to to,
// as the engine sets it: bidi (src/bidi.js's) levels, its characters set
// in a direction by setIn(k), k in source.
function resolved(bidi, source, from, to, setIn, paragraph) {
  const forced = [];
  for (let k = from; k < to; k++) {
    const value = setIn(k);
    if (value !== "ltr" && value !== "rtl") continue;
    const last = forced[forced.length - 1];
    if (last && last.end === k - from && last.direction === value) last.end++;
    else forced.push({ start: k - from, end: k - from + 1, direction: value });
  }
  return Array.from(bidi.levels(source.slice(from, to), paragraph, forced).levels, (level) => (level % 2 ? "rtl" : "ltr"));
}

// The paragraphs an edit touched, in text: { from, to }.
function paragraphsOf(text, edit) {
  const from = text.lastIndexOf("\n", edit.start - 1) + 1;
  const after = text.indexOf("\n", edit.newEnd);
  return { from, to: after < 0 ? text.length : after };
}

// After an edit (old the text before, text after, at where the caret was
// or null, runs the formatting after followEdit), the characters to set in
// a direction so nothing moves but what was typed, and that goes where the
// caret showed: each { start, end, direction }, in order. A space or
// punctuation at either end of what was typed or pasted takes the caret's
// direction ("ltr" or "rtl"; null for none), if the bidi algorithm would
// give it the other one (inside it, the algorithm decides); then any space
// or punctuation in its paragraphs that the edit flipped keeps the
// direction it had. Punctuation between two digits is left as it is: in a
// number (1,000) it goes with them. bidi: src/bidi.js's; paragraph: the
// paragraph's direction, "ltr", "rtl" or "auto".
export function directionPins(runs, old, text, at, direction, bidi, paragraph = "ltr") {
  if (!bidi || old === text) return [];
  const edit = editOf(old, text, at);
  const delta = text.length - old.length;
  const { from, to } = paragraphsOf(text, edit);
  const digit = (char) => /\p{Nd}/u.test(char ?? "");
  const pinnable = (k) => bidi.forceable(text[k]) && !(digit(text[k - 1]) && digit(text[k + 1]));
  const typed = (k) => k >= edit.start && k < edit.newEnd;
  const oldIndex = (k) => (k < edit.start ? k : k - delta);
  // Before: the old text, with the formatting it had (the runs, mapped
  // back; what was taken out had none that matters now).
  const before = resolved(bidi, old, from, to - delta, (k) => (k < edit.start ? directionSetAt(runs, k) : k >= edit.oldEnd ? directionSetAt(runs, k + delta) : null), paragraph);
  const pins = new Map();
  const setNow = (k) => pins.get(k) ?? directionSetAt(runs, k);
  if ((direction === "ltr" || direction === "rtl") && edit.newEnd > edit.start) {
    const now = resolved(bidi, text, from, to, setNow, paragraph);
    const edges = new Set();
    for (let k = edit.start; k < edit.newEnd && bidi.forceable(text[k]); k++) edges.add(k);
    for (let k = edit.newEnd - 1; k >= edit.start && bidi.forceable(text[k]); k--) edges.add(k);
    for (const k of edges) if (pinnable(k) && now[k - from] !== direction) pins.set(k, direction);
  }
  // What was there and flipped keeps its direction; pinning one may flip
  // another, so again till none does.
  for (let round = 0; round < 4; round++) {
    const now = resolved(bidi, text, from, to, setNow, paragraph);
    let flipped = false;
    for (let k = from; k < to; k++) {
      if (typed(k) || pins.has(k) || !pinnable(k)) continue;
      const then = before[oldIndex(k) - from];
      if (now[k - from] === then) continue;
      pins.set(k, then);
      flipped = true;
    }
    if (!flipped) break;
  }
  const out = [];
  for (const k of [...pins.keys()].sort((a, b) => a - b)) {
    const last = out[out.length - 1];
    if (last && last.end === k && last.direction === pins.get(k)) last.end++;
    else out.push({ start: k, end: k + 1, direction: pins.get(k) });
  }
  return out;
}

// The formatting after an edit, with directionPins' pins set as
// directionPin: not the Character panel's characterDirection, which the
// user sets, but the engine's the same where that isn't set (engineLayout).
// What was typed or pasted keeps no pin it took from a run; and in the
// paragraphs edited, a pin that changes nothing, the text set the same
// without it, goes.
export function pinDirections(runs, old, text, at, direction, bidi, paragraph = "ltr") {
  if (!bidi || old === text) return runs;
  const edit = editOf(old, text, at);
  let out = edit.newEnd > edit.start ? setAttribute(runs, edit.start, edit.newEnd, "layout", "directionPin", undefined) : runs;
  for (const pin of directionPins(out, old, text, at, direction, bidi, paragraph)) {
    out = setAttribute(out, pin.start, pin.end, "layout", "directionPin", pin.direction);
  }
  const { from, to } = paragraphsOf(text, edit);
  const pinned = [];
  for (const run of out) {
    if (!run.layout.directionPin || run.layout.characterDirection) continue;
    for (let k = Math.max(run.start, from); k < Math.min(run.end, to); k++) pinned.push(k);
  }
  if (pinned.length === 0) return out;
  const dropped = new Set();
  const setIn = (k) => (dropped.has(k) ? null : directionSetAt(out, k));
  const whole = resolved(bidi, text, from, to, setIn, paragraph);
  for (const k of pinned) {
    dropped.add(k);
    const without = resolved(bidi, text, from, to, setIn, paragraph);
    if (without.some((value, i) => value !== whole[i])) dropped.delete(k);
  }
  for (const k of dropped) out = setAttribute(out, k, k + 1, "layout", "directionPin", undefined);
  return out;
}

// The runs over a paragraph from start, length characters long, as the
// engine takes them (each { start, end, ...layout, modifiers }, the
// OpenType settings as features) and its paints (each { start, end, paint },
// render.js's Paint).
export function runsIn(runs, start, length) {
  const out = { runs: [], paints: [] };
  for (const run of runs) {
    const from = Math.max(run.start, start) - start;
    const to = Math.min(run.end, start + length) - start;
    if (to <= from) continue;
    if (Object.keys(run.layout).length > 0 || run.modifiers.length > 0) {
      out.runs.push({ start: from, end: to, ...engineLayout(run.layout), ...(run.modifiers.length > 0 ? { modifiers: run.modifiers } : {}) });
    }
    if (Object.keys(run.paint).length > 0) out.paints.push({ start: from, end: to, paint: renderPaint(run.paint) });
  }
  return out;
}

// The OpenType settings the Character panel's OpenType menu has, as
// InDesign's: each layout key and the features it turns on or off.
const FIGURES = {
  "tabular-lining": ["tnum", "lnum"], "proportional-oldstyle": ["pnum", "onum"],
  "proportional-lining": ["pnum", "lnum"], "tabular-oldstyle": ["tnum", "onum"],
};
export const OPENTYPE = {
  noLigatures: () => ["-liga"],
  discretionaryLigatures: () => ["dlig"],
  noContextual: () => ["-calt"],
  fractions: () => ["frac"],
  ordinals: () => ["ordn"],
  swash: () => ["swsh"],
  titling: () => ["titl"],
  caseForms: () => ["case"],
  slashedZero: () => ["zero"],
  figures: (value) => FIGURES[value] ?? [],
  // "1, 3": ss01 and ss03.
  stylisticSets: (value) => String(value).split(/[\s,]+/).map(Number).filter((n) => Number.isInteger(n) && n >= 1 && n <= 20)
    .map((n) => `ss${String(n).padStart(2, "0")}`),
};

// A run's layout as the engine takes it: its OpenType settings a list of
// features; a direction pin its characterDirection, unless it has its own.
export function engineLayout(layout) {
  const out = {};
  const features = [];
  for (const [key, value] of Object.entries(layout)) {
    if (key === "directionPin") {
      if (!layout.characterDirection) out.characterDirection = value;
    } else if (OPENTYPE[key]) {
      if (value) features.push(...OPENTYPE[key](value));
    } else {
      out[key] = value;
    }
  }
  if (features.length > 0) out.features = [...(out.features ?? []), ...features];
  return out;
}

// A run's paint as render.js takes it: the underline's and strikethrough's
// style, gap color and skipping descenders, kept as keys of their own
// (underlineStyle, underlineGap, underlineSkipInk, strikethroughStyle), in
// their Decoration.
export function renderPaint(paint) {
  const { underlineStyle, underlineGap, underlineSkipInk, strikethroughStyle, ...out } = paint;
  if (out.underline) {
    const more = {
      ...(underlineStyle ? { style: underlineStyle } : {}), ...(underlineGap ? { gap: underlineGap } : {}),
      ...(underlineSkipInk ? { skipInk: true } : {}),
    };
    if (Object.keys(more).length > 0) out.underline = { ...(out.underline === true ? {} : out.underline), ...more };
  }
  if (out.strikethrough && strikethroughStyle) {
    out.strikethrough = { ...(out.strikethrough === true ? {} : out.strikethrough), style: strikethroughStyle };
  }
  return out;
}

// Runs from character styles as the demo kept them before (each { start,
// end, layout, paint, modifiers }, overlapping, a later one's settings
// winning): each piece of text gets the settings over it, and every
// modifier, the later's params for one on both.
export function flattened(styles) {
  const cuts = [...new Set(styles.flatMap((style) => [style.start, style.end]))].sort((a, b) => a - b);
  const runs = [];
  for (let k = 0; k + 1 < cuts.length; k++) {
    const [start, end] = [cuts[k], cuts[k + 1]];
    const over = styles.filter((style) => style.start <= start && style.end >= end);
    const modifiers = new Map();
    for (const style of over) for (const use of style.modifiers ?? []) modifiers.set(use.id, { id: use.id, params: { ...use.params } });
    runs.push({
      start, end,
      layout: Object.assign({}, ...over.map((style) => style.layout)),
      paint: Object.assign({}, ...over.map((style) => style.paint)),
      modifiers: [...modifiers.values()],
    });
  }
  return normalized(runs);
}
