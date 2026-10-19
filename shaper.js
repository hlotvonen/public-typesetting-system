// harfbuzzjs → Item[]
//
// A Font here is the engine's font: ascender and descender in em, its
// variation axes, plus what the shaper and renderer need. The engine reads
// only ascender, descender and axes.

import * as hb from "https://cdn.jsdelivr.net/npm/harfbuzzjs@1.6.3/dist/index.mjs";

// Breaking spaces. No-break and figure spaces are not break candidates.
const SPACE = /[ \u2000-\u2006\u2008-\u200A\u205F\u3000]/;

export function loadFont(data, name) {
  const face = new hb.Face(new hb.Blob(data));
  const hbFont = new hb.Font(face);
  const upem = face.upem;
  const { ascender, descender } = hbFont.hExtents();
  const axes = {};
  for (const [tag, axis] of Object.entries(face.getAxisInfos())) {
    axes[tag] = { min: axis.min, default: axis.default, max: axis.max };
  }

  // One harfbuzz font per set of axis values, rounded to 0.1, and paths per
  // glyph and set. Every line can have its own width-axis value, so both
  // caches are emptied when they grow past a limit.
  const instances = new Map();
  const paths = new Map();
  const instance = (variations) => {
    const key = variationKey(variations);
    if (!key) return hbFont;
    if (!instances.has(key)) {
      if (instances.size >= MAX_INSTANCES) {
        instances.clear();
        paths.clear();
      }
      const font = new hb.Font(face);
      font.setVariations(Object.entries(variations).map(([tag, value]) => new hb.Variation(tag, round(value))));
      instances.set(key, font);
    }
    return instances.get(key);
  };

  return {
    name,
    upem,
    ascender: ascender / upem,
    descender: descender / upem,
    axes,
    instance,
    // SVG path in font units, y up, at the given axis values.
    glyphPath(gid, variations) {
      const key = `${gid}|${variationKey(variations)}`;
      if (!paths.has(key)) paths.set(key, instance(variations).glyphToPath(gid));
      return paths.get(key);
    },
  };
}

const MAX_INSTANCES = 256;

function round(value) {
  return Math.round(value * 10) / 10;
}

// A stable string for a set of axis values, rounded to 0.1; "" for none.
export function variationKey(variations) {
  if (!variations) return "";
  return Object.keys(variations).sort().map((tag) => `${tag}=${round(variations[tag])}`).join(",");
}

// variations: axis values to shape at, e.g. { wdth: 80 }; the font's
// defaults if left out.
export function shape(paragraph, variations) {
  const { text, style: { font, fontSize } } = paragraph;
  const buffer = new hb.Buffer();
  buffer.addText(text); // UTF-16, so clusters are indices into text
  buffer.guessSegmentProperties();
  hb.shape(font.instance(variations), buffer);

  // One font and size per paragraph for now; items carry their own so mixed
  // runs need no change downstream.
  const positions = buffer.getGlyphPositions();
  const scale = fontSize / font.upem;
  const ascent = font.ascender * fontSize;
  const descent = -font.descender * fontSize;
  return buffer.getGlyphInfos().map((info, index) => ({
    kind: "glyph",
    gid: info.codepoint,
    char: info.cluster,
    font,
    size: fontSize,
    width: positions[index].xAdvance * scale,
    ascent,
    descent,
    isSpace: SPACE.test(text[info.cluster]),
    variations: variations ?? null,
    scaleX: 1,
    x: 0,
  }));
}
