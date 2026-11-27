import { inRanges } from "./util.js";

// A color for text by where it falls once set: the first letter or word of
// each line, its last word, or the letter on the column's middle (a
// mesostic's spine). Which text that is changes as the text is set again.
export default {
  id: "color-by-place",
  name: "Color by place",
  ranged: true,
  params: {
    place: {
      type: "select", default: "first-word", label: "Place",
      options: [
        { value: "first-letter", label: "Each line's first letter" }, { value: "first-word", label: "Each line's first word" },
        { value: "last-word", label: "Each line's last word" }, { value: "middle", label: "The letter on the column's middle" },
      ],
    },
    color: { type: "color", default: "#d6336c", label: "Color" },
  },

  decorate(line, ctx, params) {
    const { text } = ctx;
    const lead = line.lead ?? 0;
    const items = line.items.filter((item, k) => k >= lead && item.kind !== "line-end");
    const letters = items.filter((item) => item.char >= 0 && !item.isSpace && /\S/u.test(text[item.char] ?? ""));
    if (letters.length === 0) return [];
    const chars = letters.map((item) => item.char);
    const [first, last] = [Math.min(...chars), Math.max(...chars)];
    let chosen;
    if (params.place === "first-letter") {
      chosen = (item) => item.char === first;
    } else if (params.place === "first-word") {
      let end = first;
      while (end < text.length && /\S/u.test(text[end])) end++;
      chosen = (item) => item.char >= first && item.char < end;
    } else if (params.place === "last-word") {
      let start = last;
      while (start > 0 && /\S/u.test(text[start - 1])) start--;
      // A hyphen the line ends with is its last word's.
      chosen = (item) => (item.char >= start && item.char <= last) || (item.char < 0 && !item.isSpace);
    } else {
      const { x0, x1 } = line.span ?? ctx.frame;
      const middle = (x0 + x1) / 2;
      const on = letters.find((item) => item.x <= middle && middle < item.x + (item.drawnWidth ?? item.width));
      if (!on) return [];
      chosen = (item) => item.char === on.char;
    }
    for (const item of items) {
      if (!chosen(item) || (item.char >= 0 && !inRanges(params.ranges, item.char))) continue;
      item.paint = { ...item.paint, fill: params.color, tint: 1 };
    }
    return [];
  },
};
