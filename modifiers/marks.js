import { extentOf, inRanges } from "./util.js";

// Marks over or under text, as Japanese kenten (emphasis dots) are, for
// any script: a dot, a circle, a triangle, a bar or some text, over each
// letter, word or syllable, or between syllables (syl·la·ble), where it
// makes room for the mark. Syllables are where the hyphenator would break
// words, in the text's language, whatever the hyphenation settings; and
// each Hangul syllable, kanji and kana is one (a small kana, as ゃ or っ,
// the long vowel mark ー and ん, with the kana before it: しん·ぶん), in
// any language. A kanji is one, its reading unknown.
// Over or under, a line's marks are in a row, past the ink of its marked
// letters. The marks don't change the line's height. They're drawn over
// the text, or under it (behind it, where they overlap).
export default {
  id: "marks",
  name: "Marks",
  ranged: true,
  params: {
    mark: {
      type: "select", default: "dot", label: "Mark",
      options: [
        { value: "dot", label: "Dot" }, { value: "circle", label: "Circle" }, { value: "triangle", label: "Triangle" },
        { value: "bar", label: "Bar" }, { value: "text", label: "Text" },
      ],
    },
    text: { type: "text", default: "*", label: "Text (for Mark: Text)" },
    at: {
      type: "select", default: "letter", label: "At",
      options: [
        { value: "letter", label: "Each letter" }, { value: "word", label: "Each word" },
        { value: "syllable", label: "Each syllable" }, { value: "between", label: "Between syllables" },
      ],
    },
    side: {
      type: "select", default: "over", label: "Side",
      options: [{ value: "over", label: "Over" }, { value: "under", label: "Under" }, { value: "inline", label: "On the line" }],
    },
    size: { type: "number", default: 25, min: 5, max: 100, step: 5, label: "Size (% of the text's)" },
    offset: { type: "number", default: 1, min: -12, max: 12, step: 0.5, unit: "length", label: "Distance" },
    color: { type: "color", default: "#000000", label: "Color" },
    layer: {
      type: "select", default: "over", label: "Drawn",
      options: [{ value: "over", label: "Over the text" }, { value: "under", label: "Under the text" }],
    },
    punctuation: { type: "boolean", default: false, label: "Punctuation too" },
  },

  // Between syllables, room for each mark: a gap there, as wide as the mark
  // and its distance on either side.
  gaps(ctx, params) {
    if (params.at !== "between") return [];
    return syllableBreaks(ctx, params);
  },

  glue(space, ctx, params) {
    if (params.at !== "between" || space.kind !== "gap" || !inRanges(params.ranges, space.char)) return;
    if (!syllableBreaks(ctx, params).includes(space.char)) return;
    const size = (space.em ?? ctx.style.fontSize) * params.size / 100;
    space.natural = markWidth(params, size, ctx) + 2 * Math.max(params.offset, 0);
    space.kind = "fixed";
    space.shrink = 0;
    space.stretch = 0;
    space.overstretch = false;
    space.limits = { shrink: 0, stretch: 0 };
    delete space.more;
  },

  decorate(line, ctx, params) {
    const shapes = markShapes(line, ctx, params);
    return params.layer === "under" ? shapes.map((shape) => ({ ...shape, layer: "under" })) : shapes;
  },
};

// The line's marks.
function markShapes(line, ctx, params) {
  const { text } = ctx;
  const marked = (char) => char >= 0 && inRanges(params.ranges, char)
    && (params.punctuation ? /\S/u : /[\p{L}\p{N}]/u).test(text[char] ?? "");
  const items = line.items.filter((item, k) => k >= (line.lead ?? 0) && item.kind !== "line-end" && !item.isSpace && marked(item.char));
  if (items.length === 0) return [];
  // The row: past the ink of all the line's marked letters.
  const row = extentOf(items, { ink: true });
  const shapes = [];
  if (params.at === "between") {
    // At each break inside the line, centered in the room between the
    // letters on either side, as drawn.
    const byChar = new Map();
    for (const item of items) if (!byChar.has(item.char)) byChar.set(item.char, item);
    for (const at of syllableBreaks(ctx, params)) {
      const before = [...byChar.keys()].filter((char) => char < at).pop();
      const after = byChar.get(at);
      if (before === undefined || !after) continue;
      const left = byChar.get(before);
      const [a, b] = left.x <= after.x ? [left, after] : [after, left];
      const x = ((a.x + (a.drawnWidth ?? a.width)) + b.x) / 2;
      shapes.push(...markAt(x, [left, after], row, ctx, params));
    }
    return shapes;
  }
  // Groups of items, each marked once at its middle.
  const keyOf = groupKey(text, params, ctx);
  const groups = new Map();
  for (const item of items) {
    const key = keyOf(item.char);
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(item);
  }
  for (const group of groups.values()) {
    const x0 = Math.min(...group.map((item) => item.x));
    const x1 = Math.max(...group.map((item) => item.x + (item.drawnWidth ?? item.width)));
    shapes.push(...markAt((x0 + x1) / 2, group, row, ctx, params));
  }
  return shapes;
}

// Where words break into syllables inside the ranges: the hyphenator's
// points, between two letters, and between two syllabic characters.
function syllableBreaks(ctx, params) {
  const { text } = ctx;
  const points = new Set(ctx.hyphenationPoints?.() ?? []);
  for (let at = 1; at < text.length; at++) {
    if (SYLLABIC.test(text[at - 1]) && SYLLABIC.test(text[at]) && !ATTACHED.test(text[at])) points.add(at);
  }
  return [...points].sort((a, b) => a - b).filter((at) => inRanges(params.ranges, at - 1) && inRanges(params.ranges, at)
    && /\p{L}/u.test(text[at - 1] ?? "") && /\p{L}/u.test(text[at] ?? ""));
}

// Characters that are a syllable each: Hangul syllables, kanji (and the
// iteration mark 々), hiragana and katakana, Yi. Of these, small kana, the
// long vowel mark and the syllabic n go with the one before.
const SYLLABIC = /[\u{AC00}-\u{D7A3}\p{Script=Han}\p{Script=Hiragana}\p{Script=Katakana}\p{Script=Yi}々ー]/u;
const ATTACHED = /[ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶㇰ-ㇿーんン]/u;

// What a character is marked with: its letter (its first character, with
// the marks on it), its word, or its syllable.
function groupKey(text, params, ctx) {
  if (params.at === "letter") return (char) => char;
  const starts = [];
  for (const match of text.matchAll(/\S+/gu)) starts.push(match.index);
  if (params.at === "syllable") starts.push(...syllableBreaks(ctx, params));
  starts.sort((a, b) => a - b);
  return (char) => {
    let key = -1;
    for (const start of starts) {
      if (start > char) break;
      key = start;
    }
    return key;
  };
}

function markWidth(params, size, ctx) {
  if (params.mark !== "text") return params.mark === "bar" ? size * 2 : size;
  return (ctx.measure?.(params.text) ?? 0) * size / (ctx.style?.fontSize || size || 1);
}

// The mark over, under or on the line at x, for items, its row past
// { top, bottom }.
function markAt(x, items, { top, bottom }, ctx, params) {
  const sizeOf = Math.max(...items.map((item) => item.size));
  const size = sizeOf * params.size / 100;
  const raised = (items[0].rise ?? 0) + (items[0].baselineShift ?? 0);
  const gap = params.offset;
  const fill = params.color;
  if (params.mark === "text") {
    const glyphs = ctx.shape?.(params.text, { font: items[0].font, fontSize: size }) ?? [];
    const width = glyphs.reduce((sum, glyph) => sum + glyph.width, 0);
    const font = items[0].font;
    const y = params.side === "over" ? top + gap - size * (font.descender ?? -0.2)
      : params.side === "under" ? bottom - gap - size * (font.ascender ?? 0.8)
        : raised;
    let pen = x - width / 2;
    const out = [];
    for (const glyph of glyphs) {
      out.push({
        kind: "glyph", font: glyph.font, gid: glyph.gid, size: glyph.size, variations: glyph.variations,
        x: pen + (glyph.dx ?? 0), y: y + (glyph.dy ?? 0), fill,
      });
      pen += glyph.width;
    }
    return out;
  }
  const height = params.mark === "bar" ? size / 4 : size;
  // The mark's middle: past the text by the distance, or a third of the
  // text's size up, about the middle of its small letters.
  const cy = params.side === "over" ? top + gap + height / 2
    : params.side === "under" ? bottom - gap - height / 2
      : raised + sizeOf / 3;
  const r = size / 2;
  const f = (v) => Math.round(v * 100) / 100;
  if (params.mark === "dot" || params.mark === "circle") {
    const open = params.mark === "circle";
    const ring = open ? r - size / 12 : r;
    return [{
      kind: "path", d: `M${f(x - ring)} ${f(cy)}A${f(ring)} ${f(ring)} 0 1 0 ${f(x + ring)} ${f(cy)}A${f(ring)} ${f(ring)} 0 1 0 ${f(x - ring)} ${f(cy)}Z`,
      fill: open ? "none" : fill, ...(open ? { stroke: fill, strokeWidth: size / 6 } : {}),
    }];
  }
  if (params.mark === "triangle") {
    // Pointing at the text.
    const tip = params.side === "under" ? 1 : -1;
    return [{ kind: "path", d: `M${f(x - r)} ${f(cy - tip * r)}L${f(x + r)} ${f(cy - tip * r)}L${f(x)} ${f(cy + tip * r)}Z`, fill }];
  }
  return [{ kind: "rect", x: x - size, y: cy - height / 2, width: size * 2, height, fill }];
}
