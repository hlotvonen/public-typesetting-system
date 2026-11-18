import softJustify from "../modifiers/soft-justify.js";
import spaceAxis from "../modifiers/center-on-word-space.js";
import { axisOf, eachNaturalCenter, isWordSpace } from "../modifiers/util.js";

// The modifier, with these fields on every pin it returns.
function withPins(modifier, fields) {
  return { ...modifier, pins: (line, ctx, params) => (modifier.pins(line, ctx, params) ?? []).map((pin) => ({ ...pin, ...fields })) };
}

// Space axis, holding at the axis the word space nearest the line's middle
// that lets the text before it and after it shrink or stretch to where Soft
// justify would put the line's ends (from line.ragZone, as its glue set it);
// the nearest of all if none does.
const fittingAxis = {
  ...spaceAxis,
  pins(line, ctx, params) {
    const axis = axisOf(line, params);
    const centers = new Map();
    const spaces = [];
    eachNaturalCenter(line, (item, e, center) => {
      if (e < 0) return;
      centers.set(e, center);
      if (isWordSpace(line.expansions[e])) spaces.push({ e, center });
    });
    if (spaces.length === 0) return [];
    const middle = line.naturalWidth * axis.fraction;
    spaces.sort((a, b) => Math.abs(a.center - middle) - Math.abs(b.center - middle));
    const pick = (e) => [{ at: "expansion", expansion: e, x: axis.x, required: true }];

    const { x0, x1 } = line.span;
    const width = x1 - x0;
    const target = Number.isFinite(line.ragZone) ? Math.max(width - line.ragZone, 0) : width;
    let stretch = 0;
    for (const e of line.expansions) stretch += amountOf(e, "stretch");
    if (line.naturalWidth >= target || ctx.isLastLine) return pick(spaces[0].e);
    const length = Math.min(target, line.naturalWidth + stretch);
    const start = x0 + Math.min(Math.max(line.align ?? 0, 0), 1) * (width - length);
    const need = { before: axis.x - start, after: start + length - axis.x };

    for (const space of spaces) {
      const sides = { before: { natural: space.center, stretch: 0, shrink: 0 }, after: { natural: line.naturalWidth - space.center, stretch: 0, shrink: 0 } };
      line.expansions.forEach((e, k) => {
        const center = centers.get(k);
        const share = k === space.e ? [["before", 0.5], ["after", 0.5]] : center === undefined ? [] : [[center < space.center ? "before" : "after", 1]];
        for (const [side, f] of share) {
          sides[side].stretch += f * amountOf(e, "stretch");
          sides[side].shrink += f * amountOf(e, "shrink");
        }
      });
      const fits = (side) => sides[side].natural - sides[side].shrink <= need[side] + 1e-6 && need[side] <= sides[side].natural + sides[side].stretch + 1e-6;
      if (fits("before") && fits("after")) return pick(space.e);
    }
    return pick(spaces[0].e);
  },
};

// How far an expansion can stretch or shrink, its further parts included.
function amountOf(e, way) {
  let sum = e[way];
  for (const part of e.more ?? []) sum += part[way];
  return sum;
}

// A break after a single word, forbidden unless nothing else fits.
const noOneWord = {
  id: "no-one-word",
  name: "No one-word lines",
  breakPenalty(candidate, ctx) {
    return /\s/.test(ctx.text.slice(ctx.startChar, candidate.char).trim()) ? 0 : 10000;
  },
};

// Soft justify with Space axis made lines of one word: Space axis's pin is
// required, and Soft justify's two pins, the line's ends, seldom fit with it,
// as both halves of the line then have to stretch to their side. Dropping
// them cost a million; a one-word line has no space to hold, so nothing to
// drop, and cost less even ending far short of the zone.
//
// Chosen: B, now Soft justify's own. Before is how it was.
const before = withPins(softJustify, { alone: false, dropCost: undefined });

export default {
  title: "Space axis + Soft justify: lines of one word",
  settings: "./space-axis-soft-justify.json",
  variants: [
    {
      label: "Before",
      note: "Dropping Soft justify's pins costs a million.",
      registry: { "soft-justify": before },
    },
    {
      label: "A. If they fit",
      note: "Soft justify's pins cost nothing to drop: such lines are ragged around the axis.",
      registry: { "soft-justify": withPins(softJustify, { alone: false, dropCost: 0 }) },
    },
    {
      label: "B. Each end on its own (chosen, now Soft justify's)",
      note: "Soft justify's two pins kept or dropped one at a time, for nothing: the end that fits is kept.",
    },
    {
      label: "C. Axis picks a space that fits",
      note: "Space axis takes the space nearest the middle that lets both halves reach Soft justify's ends; dropping still costs a million.",
      registry: { "center-on-word-space": fittingAxis, "soft-justify": before },
    },
    {
      label: "C + B",
      note: "Both: more lines fully stretched, the rest keeping the end that fits.",
      registry: { "center-on-word-space": fittingAxis },
    },
    {
      label: "D. Drop cost 1000",
      note: "Soft justify's pins cost 1000 to drop, about a very loose line, instead of a million.",
      registry: { "soft-justify": withPins(softJustify, { alone: false, dropCost: 1000 }) },
    },
    {
      label: "E. No one-word lines",
      note: "A break after one word forbidden unless nothing else fits; the pins still drop.",
      registry: { "soft-justify": before, "no-one-word": noOneWord },
      modifiers: (stack) => [...stack, { id: "no-one-word", enabled: true, params: {} }],
    },
  ],
};
