import { applyLimits } from "./util.js";

// Ragged, with a tolerance zone at the ragged side. A line that ends in the
// zone stays as it is. One that ends short of it is stretched, within the
// paragraph's justification settings (word spacing, letter spacing, glyph
// scaling), toward the zone's edge: all the way if the settings allow it,
// otherwise as far as they do. One too long for the span is shrunk to fit,
// as far as the settings allow. The last line is never stretched, unless
// Last line too is on: then it's set as the others, its zone costing as
// theirs do (line.ragLastLine).
//
// The zone is measured from the span's right edge for flush left text, and
// split between the two sides as align says otherwise (Center, Alternate
// rag): a line is stretched to the span's width less the zone, then placed
// by align.
//
// The zone is also the line's rag zone: room the line leaves within it costs
// what it does in any ragged line, and room past it costs more, steeply. So
// the paragraph composer doesn't end a line far short of the zone to save a
// hyphen or a tight line elsewhere, as it would if only the usual cost
// applied: a line already stretched as far as it can costs little more for
// ending further short. Within the zone, lines are chosen as in plain rag.
//
// Its pins, the line's start and end, are each held only if it fits, on its
// own and at no cost: with another modifier's pins in the way, such as Space
// axis's, the end that can still reach its place does, and the other is
// ragged. (Dropped together for a million, as justify's are, a line of one
// word, with no space for Space axis to hold, cost less.)
//
// Fuzzy D and Swiss rag after it in the stack take its zone as their own and
// widen it, and it stretches a line toward the zone the line ends up with
// (line.ragZone, as the last glue left it), so they agree.
export default {
  id: "soft-justify",
  name: "Soft justify",

  params: {
    zone: { type: "number", default: 50, min: 0, max: 1000, step: 1, label: "Tolerance zone (pt)" },
    lastLine: { type: "boolean", default: false, label: "Last line too" },
  },

  glue(line, ctx, params) {
    for (const e of line.expansions) applyLimits(e, { stretch: !ctx.isLastLine || params.lastLine });
    line.ragZone = params.zone;
    line.ragLastLine = Boolean(params.lastLine);
  },

  pins(line, ctx, params) {
    if (ctx.isLastLine && !params.lastLine) return [];
    const { x0, x1 } = line.span;
    const width = x1 - x0;
    const zone = Number.isFinite(line.ragZone) ? line.ragZone : params.zone;
    const target = Math.max(width - zone, 0);
    if (line.naturalWidth >= target) return [];

    // As far toward the zone's edge as the expansions can stretch.
    let stretch = 0;
    for (const e of line.expansions) {
      stretch += e.stretch;
      for (const part of e.more ?? []) stretch += part.stretch;
    }
    const length = Math.min(target, line.naturalWidth + stretch);
    if (length - line.naturalWidth < 1e-6) return [];
    const start = x0 + Math.min(Math.max(line.align ?? 0, 0), 1) * (width - length);
    return [{ at: "start", x: start, ...IF_IT_FITS }, { at: "end", x: start + length, ...IF_IT_FITS }];
  },
};

// A pin held only if it fits, on its own and at no cost.
export const IF_IT_FITS = { alone: true, dropCost: 0 };
