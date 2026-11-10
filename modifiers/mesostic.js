import { AXIS_POSITION, axisOf } from "./util.js";

// A mesostic: the string reads down an axis, at the position's share of the
// span (the center at 50%). Each line is anchored on the string's next
// character, matched ignoring case, the occurrence nearest the same share of
// the line (at natural spacing); a space anchors on a word space. A line
// without that character is aligned to the axis's position, and the character
// carries over to the next line. The string repeats when it runs out.
//
// The position in the string is per-line state: it depends on which earlier
// lines had their character, not just on how many lines came before.
export default {
  id: "mesostic",
  name: "Mesostic",
  params: {
    string: { type: "text", default: "Call me Ishmael", label: "String" },
    count: {
      type: "select", default: "story",
      options: [
        { value: "story", label: "Across paragraphs" },
        { value: "paragraph", label: "Restart each paragraph" },
      ],
      label: "Continue the string",
    },
    position: AXIS_POSITION,
  },

  pins(line, ctx, params) {
    const char = currentChar(ctx, params);
    if (char === null) return [];
    const axis = axisOf(line, params);
    const anchor = char.trim() === "" ? { at: "space" } : { at: "letter", letter: char };
    return [{ ...anchor, near: axis.fraction, x: axis.x, required: true }];
  },

  // A line its pin holds doesn't use align, so it needn't know whether it has one.
  align(line, ctx, params) {
    return currentChar(ctx, params) === null ? undefined : axisOf(line, params).fraction;
  },

  // Moves on to the next character if this line had the current one.
  lineEnd(line, ctx, params) {
    const index = position(ctx, params);
    const char = currentChar(ctx, params);
    return { mesosticIndex: char !== null && has(line, ctx.text, char) ? index + 1 : index };
  },

  // Carries the position in the string to the next paragraph, across
  // paragraphs; restarting each paragraph, nothing.
  paragraphEnd(lines, ctx, params) {
    return params.count === "story" ? { mesosticIndex: position(ctx, params) } : {};
  },
};

// Position in the string before this line: from the previous line in the
// paragraph, else from the previous paragraph or 0.
function position(ctx, params) {
  if (ctx.lineState.mesosticIndex !== undefined) return ctx.lineState.mesosticIndex;
  return params.count === "story" ? ctx.state.mesosticIndex ?? 0 : 0;
}

function currentChar(ctx, params) {
  const chars = [...params.string];
  if (chars.length === 0) return null;
  return chars[position(ctx, params) % chars.length];
}

// Whether the line has an anchor for `char`: a word space for a space,
// otherwise an item whose character matches ignoring case.
function has(line, text, char) {
  const { items, expansions } = line;
  if (char.trim() === "") return expansions.some((e) => e.count > 0 && items[e.after + 1].isSpace);
  const target = char.toLowerCase();
  return items.some((item) => !item.isSpace && item.char >= 0
    && text.slice(item.char, item.char + char.length).toLowerCase() === target);
}
