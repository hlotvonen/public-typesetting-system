import { AXIS_POSITION, axisOf, eachNaturalCenter, isWordSpace } from "./util.js";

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
    const axis = axisOf(line, params);
    const char = currentChar(ctx, params);
    const anchor = char === null ? null : anchorFor(line, ctx.text, char, axis.fraction);
    if (!anchor) return [];
    return [{ ...anchor, x: axis.x, required: true }];
  },

  // A line its pin holds doesn't use align, so it needn't know whether it has one.
  align(line, ctx, params) {
    return currentChar(ctx, params) === null ? undefined : axisOf(line, params).fraction;
  },

  // Moves on to the next character if this line had the current one.
  lineEnd(line, ctx, params) {
    const index = position(ctx, params);
    const char = currentChar(ctx, params);
    const found = char !== null && anchorFor(line, ctx.text, char, axisOf(line, params).fraction) !== null;
    return { mesosticIndex: found ? index + 1 : index };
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

// The pin target for `char` nearest the fraction of the line's natural width
// (its middle at 0.5): a word space
// for a space, otherwise an item whose character matches ignoring case. Or
// null.
function anchorFor(line, text, char, fraction) {
  const isSpace = char.trim() === "";
  const target = char.toLowerCase();
  const middle = line.naturalWidth * fraction;
  const { items, expansions } = line;
  let best = -1;
  let bestDistance = Infinity;
  eachNaturalCenter(line, (item, expansion, center) => {
    const matches = isSpace
      ? expansion >= 0 && isWordSpace(expansions[expansion])
      : item >= 0 && (text[items[item].char] ?? "").toLowerCase() === target;
    if (!matches) return;
    const distance = Math.abs(center - middle);
    if (distance < bestDistance) {
      best = isSpace ? expansion : item;
      bestDistance = distance;
    }
  });
  if (best < 0) return null;
  return isSpace ? { at: "expansion", expansion: best } : { at: "item", item: best };
}
