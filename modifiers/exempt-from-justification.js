import { inRanges, isWordSpace } from "./util.js";

// Text a justified line doesn't stretch or shrink: a name, a code, a URL, a
// word already letterspaced. Its word spaces, or the spacing between its
// letters and its glyphs' widths, stay as they're set; the rest of the
// line takes up the difference.
export default {
  id: "exempt-from-justification",
  name: "Exempt from justification",
  ranged: true,
  params: {
    spaces: { type: "boolean", default: true, label: "Word spaces" },
    letters: { type: "boolean", default: true, label: "Letter spacing and glyphs" },
  },

  glue(space, ctx, params) {
    if (space.char < 0) return;
    const words = isWordSpace(space) || space.kind === "fixed";
    if (words ? !params.spaces : !params.letters) return;
    // A word space or a glyph at its own character; anything between two
    // letters with both of them in.
    const inside = words || space.kind === "glyph"
      ? inRanges(params.ranges, space.char)
      : inRanges(params.ranges, space.char) && inRanges(params.ranges, space.char - 1);
    if (!inside) return;
    // Every part held, kept (a glyph's scaling is one), so the line's
    // other glyphs scale as they would.
    space.shrink = 0;
    space.stretch = 0;
    space.overstretch = false;
    const held = (part) => ({ ...part, shrink: 0, stretch: 0 });
    if (space.more) space.more = space.more.map(held);
    space.limits = { shrink: 0, stretch: 0, ...(space.limits?.more ? { more: space.limits.more.map(held) } : {}) };
  },
};
