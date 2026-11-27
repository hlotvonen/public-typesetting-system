// harfbuzzjs → Item[]
//
// shaperOf(hb) → { loadFont, shape }, around the harfbuzzjs module its user
// imports and passes in, from wherever it likes:
//
//   import * as hb from "harfbuzzjs";
//   const { loadFont, shape } = shaperOf(hb);
//
// so this file imports nothing from outside PTS. Like the hyphenator and
// bidi, the shaper is a service around the engine: the InDesign plugin
// shapes with InDesign's own.
//
// A Font here is the engine's font: ascender and descender in em, its
// variation axes, plus what the shaper and renderer need. The engine reads
// only ascender, descender, axes and covers(text), whether the font has a
// glyph for each of the text's characters, for fallback fonts; and, if the
// font has them, headline() and headlineEdges(), for where Devanagari's
// headline may stretch.

import { joiningType } from "./arabic.js";

// Breaking spaces. No-break and figure spaces are not break candidates.
const SPACE = /[ \u2000-\u2006\u2008-\u200A\u205F\u3000]/;

// Characters a font needn't have to set text: spaces, controls and format
// characters (joiners, bidi controls), and the anchored object character.
const NO_GLYPH_NEEDED = /[\p{Z}\p{Cc}\p{Cf}\uFFFC]/u;

export function shaperOf(hb) {
  // harfbuzzjs's Feature for a tag ("chws"), made once.
  const features = new Map();
  const featureOf = (tag) => {
    if (!features.has(tag)) features.set(tag, hb.Feature.fromString(tag));
    return features.get(tag);
  };

  // A font from an OpenType or TrueType file's bytes; name, for menus
  // and error messages.
  function loadFont(data, name) {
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

    const covered = new Map();
    const headlines = new Map();
    const edges = new Map();
    let substitutions = null; // the GSUB table's feature tags, read once asked for
    const { underline, strikeout } = lineMetricsOf(face, upem);
    return {
      name,
      upem,
      // Where underline and strikethrough go, for the renderer: { position,
      // thickness } in ems, position the line's top, up from the baseline
      // (an underline's is negative): the post table's and OS/2's, or
      // DEFAULT_DECORATIONS' where the font has none.
      underline,
      strikeout,
      // Whether the font has an OpenType substitution feature ("sups").
      hasFeature(tag) {
        substitutions ??= new Set(face.getTableFeatureTags("GSUB"));
        return substitutions.has(tag);
      },
      covers(text) {
        for (const char of text) {
          if (NO_GLYPH_NEEDED.test(char)) continue;
          const code = char.codePointAt(0);
          if (!covered.has(code)) covered.set(code, Boolean(hbFont.nominalGlyph(code)));
          if (!covered.get(code)) return false;
        }
        return true;
      },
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
      // The left, right, bottom and top of a glyph's ink in font units, y
      // up, from its outline's on-curve points (a curve bulging past them is
      // not counted); null for a glyph with no outline.
      glyphInk(gid, variations) {
        const ends = this.glyphPath(gid, variations).match(/[MLQC][^MLQCZ]*/g) ?? [];
        let [left, right, bottom, top] = [Infinity, -Infinity, Infinity, -Infinity];
        for (const segment of ends) {
          const numbers = segment.slice(1).trim().split(/[ ,]+/).map(Number);
          const [x, y] = numbers.slice(-2);
          if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
          [left, right, bottom, top] = [Math.min(left, x), Math.max(right, x), Math.min(bottom, y), Math.max(top, y)];
        }
        return left <= right ? { left, right, bottom, top } : null;
      },
      // Where a glyph's ink crosses a band from bottom to top (font units, y
      // up): its stretches, each [left, right], in font units, found along
      // five lines across the band. For an underline that skips descenders.
      inkAcross(gid, bottom, top, variations) {
        const font = instance(variations);
        const stretches = [];
        for (let n = 0; n <= 4; n++) stretches.push(...inkAlong(font, gid, bottom + ((top - bottom) * n) / 4));
        stretches.sort((a, b) => a[0] - b[0]);
        const out = [];
        for (const [left, right] of stretches) {
          const last = out[out.length - 1];
          if (last && left <= last[1]) last[1] = Math.max(last[1], right);
          else out.push([left, right]);
        }
        return out;
      },
      // The headline of a script whose letters hang from one (Devanagari's,
      // Bengali's, Gurmukhi's; HEADLINE_LETTERS): { bottom, top } in font
      // units, y up, where each of the script's plainest letters (क न म त)
      // is ink from one side of its advance to the other, all of them. Null
      // if the font has none of them, or they share no such band.
      headline(script, variations) {
        const key = `${script}|${variationKey(variations)}`;
        if (!headlines.has(key)) headlines.set(key, measureHeadline(script, variations));
        return headlines.get(key);
      },
      // Whether a glyph's ink is on the headline at its left and right edges
      // (its origin and its advance), so the headline joins the letter before
      // or after it: { left, right }, both false with no headline. ध is open
      // on the left.
      headlineEdges(gid, script, variations) {
        const key = `${gid}|${script}|${variationKey(variations)}`;
        if (!edges.has(key)) {
          const band = this.headline(script, variations);
          if (!band) edges.set(key, { left: false, right: false });
          else {
            const font = instance(variations);
            const advance = font.glyphHAdvance(gid);
            const near = upem * EDGE;
            const ink = inkAlong(font, gid, (band.bottom + band.top) / 2);
            edges.set(key, {
              left: ink.some(([a, b]) => a <= near && b > near),
              right: ink.some(([a, b]) => a < advance - near && b >= advance - near),
            });
          }
        }
        return edges.get(key);
      },
    };

    function measureHeadline(script, variations) {
      const font = instance(variations);
      const letters = [...(HEADLINE_LETTERS[script] ?? "")].map((char) => hbFont.nominalGlyph(char.codePointAt(0))).filter(Boolean);
      if (letters.length === 0) return null;
      const near = upem * EDGE;
      const across = (gid, y) => {
        const advance = font.glyphHAdvance(gid);
        return inkAlong(font, gid, y).some(([a, b]) => a <= near && b >= advance - near);
      };
      // Down from the ascender a unit at a time, to the band's top, then on to
      // its bottom.
      let top = null;
      let bottom = null;
      for (let y = Math.ceil(ascender); y >= 0; y--) {
        const all = letters.every((gid) => across(gid, y));
        if (all) {
          top ??= y;
          bottom = y;
        } else if (top !== null) break;
      }
      return top === null ? null : { bottom, top };
    }
  }

  // Shapes a segment: text in one font, size, script and direction.
  //
  // segment = {
  //   text, style: { font, fontSize },
  //   direction,  // "ltr" | "rtl"; HarfBuzz guesses if left out
  //   script,     // ISO 15924, e.g. "Arab"; guessed if left out or "Zzzz"
  //   language,   // BCP 47, e.g. "ar"; HarfBuzz's default if left out
  //   context,    // optional { text, start }: the text the segment is part of
  //               // and where it starts in it, so letters join across the
  //               // segment's ends (Arabic split by a font or size change)
  //   features,   // optional: OpenType features to turn on, e.g. ["chws"]
  // }
  // variations: axis values to shape at, e.g. { wdth: 80 }; the font's
  // defaults if left out.
  //
  // Items come in logical order, char an index into segment.text, whatever
  // the direction. dx and dy, in points, move a glyph from its pen position
  // (y up): HarfBuzz's offsets, which place marks on their base. In right to
  // left text HarfBuzz gives each mark before its base, positioned from the
  // base's left edge; reversed into logical order the mark follows its base,
  // and set right to left it lands at that edge again.
  //
  // A joining letter (Arabic's) a tatweel can't go before gets noTatweel:
  // HarfBuzz's SAFE_TO_INSERT_TATWEEL, which it leaves off where a lookup
  // spans the join (a ligature, a contextual form, cursive attachment), so a
  // kashida there would break what the font made.
  function shape(segment, variations) {
    const { text, style: { font, fontSize }, direction, script, language, context, features } = segment;
    const buffer = new hb.Buffer();
    const offset = context ? context.start : 0;
    // UTF-16, so clusters are indices into the text given.
    if (context) buffer.addText(context.text, offset, text.length);
    else buffer.addText(text);
    if (direction) buffer.setDirection(direction === "rtl" ? hb.Direction.RTL : hb.Direction.LTR);
    if (script && script !== "Zzzz" && script !== "Zyyy") buffer.setScript(script);
    if (language) buffer.setLanguage(language);
    buffer.guessSegmentProperties(); // whatever wasn't set
    buffer.setFlags(hb.BufferFlag.PRODUCE_SAFE_TO_INSERT_TATWEEL);
    hb.shape(font.instance(variations), buffer, (features ?? []).map((tag) => featureOf(tag)));

    let infos = buffer.getGlyphInfos();
    let positions = buffer.getGlyphPositions();
    // Visual order for right to left text: clusters descend.
    const rtl = direction ? direction === "rtl" : infos.length > 1 && infos[0].cluster > infos[infos.length - 1].cluster;
    if (rtl) {
      infos = infos.reverse();
      positions = positions.reverse();
    }

    // One font and size per segment; items carry their own so mixed runs need
    // no change downstream.
    const scale = fontSize / font.upem;
    const ascent = font.ascender * fontSize;
    const descent = -font.descender * fontSize;
    return infos.map((info, index) => {
      const char = info.cluster - offset;
      const { xAdvance, xOffset, yOffset } = positions[index];
      return {
        kind: "glyph",
        gid: info.codepoint,
        char,
        font,
        size: fontSize,
        width: xAdvance * scale,
        ascent,
        descent,
        isSpace: SPACE.test(text[char]),
        variations: variations ?? null,
        scaleX: 1,
        x: 0,
        ...(xOffset || yOffset ? { dx: xOffset * scale, dy: yOffset * scale } : {}),
        ...(!(info.flags & hb.GlyphFlag.SAFE_TO_INSERT_TATWEEL) && joins(text[char]) ? { noTatweel: true } : {}),
      };
    });
  }

  return { loadFont, shape };
}

const MAX_INSTANCES = 256;

// Underline and strikethrough for a font without its own, in ems: what the
// post and OS/2 tables would have, a line a twentieth of an em thick, the
// underline its thickness below the baseline, the strikethrough near half
// a lowercase letter's height.
export const DEFAULT_DECORATIONS = {
  underline: { position: -0.075, thickness: 0.05 },
  strikeout: { position: 0.3, thickness: 0.05 },
};

// A face's underline (post: underlinePosition, underlineThickness) and
// strikeout (OS/2: yStrikeoutPosition, yStrikeoutSize), in ems; a
// default where a table is missing or gives no thickness.
function lineMetricsOf(face, upem) {
  const read = (tag, positionAt, thicknessAt) => {
    const table = face.referenceTable(tag);
    if (!table || table.length < Math.max(positionAt, thicknessAt) + 2) return null;
    const view = new DataView(table.buffer, table.byteOffset, table.byteLength);
    const thickness = view.getInt16(thicknessAt);
    return thickness > 0 ? { position: view.getInt16(positionAt) / upem, thickness: thickness / upem } : null;
  };
  return {
    underline: read("post", 8, 10) ?? DEFAULT_DECORATIONS.underline,
    strikeout: read("OS/2", 28, 26) ?? DEFAULT_DECORATIONS.strikeout,
  };
}

// The plainest letters of each script with a headline, which carry it from
// one side to the other: its band is where they all do. Not Gurmukhi's ਮ,
// whose headline Noto Serif Gurmukhi breaks over its middle.
const HEADLINE_LETTERS = { Deva: "कनमत", Beng: "কনমত", Guru: "ਕਨਰਤ" };
// How near a glyph's edge its ink must reach to be at it, in ems: a
// headline reaches its edges, or past them (Noto Serif Devanagari's by
// 0.023 em), and a letter open there ends well short.
const EDGE = 0.02;

// A glyph's outline as straight edges [x0, y0, x1, y1], its curves cut into
// eight each, in font units; made once per harfbuzz font and glyph.
const outlines = new WeakMap();
function outlineOf(font, gid) {
  if (!outlines.has(font)) outlines.set(font, new Map());
  const cache = outlines.get(font);
  if (cache.has(gid)) return cache.get(gid);
  const edges = [];
  let start = null;
  let x = 0;
  let y = 0;
  const to = (x1, y1) => {
    edges.push([x, y, x1, y1]);
    [x, y] = [x1, y1];
  };
  const close = () => { if (start && (x !== start[0] || y !== start[1])) to(...start); };
  for (const { type, values: v } of font.glyphToJson(gid)) {
    if (type === "M") {
      close();
      [x, y] = [v[0], v[1]];
      start = [x, y];
    } else if (type === "L") to(v[0], v[1]);
    else if (type === "Q" || type === "C") {
      const [x0, y0] = [x, y];
      for (let n = 1; n <= 8; n++) {
        const t = n / 8;
        const u = 1 - t;
        if (type === "Q") to(u * u * x0 + 2 * u * t * v[0] + t * t * v[2], u * u * y0 + 2 * u * t * v[1] + t * t * v[3]);
        else {
          to(u * u * u * x0 + 3 * u * u * t * v[0] + 3 * u * t * t * v[2] + t * t * t * v[4],
            u * u * u * y0 + 3 * u * u * t * v[1] + 3 * u * t * t * v[3] + t * t * t * v[5]);
        }
      }
    } else if (type === "Z") {
      close();
      start = null;
    }
  }
  close();
  cache.set(gid, edges);
  return edges;
}

// Where a glyph's ink is along the horizontal line at y (font units): its
// intervals [from, to], left to right, by the nonzero rule, as it's filled.
function inkAlong(font, gid, y) {
  const crossings = [];
  for (const [x0, y0, x1, y1] of outlineOf(font, gid)) {
    if ((y0 <= y) === (y1 <= y)) continue;
    crossings.push([x0 + ((y - y0) / (y1 - y0)) * (x1 - x0), y1 > y0 ? 1 : -1]);
  }
  crossings.sort((a, b) => a[0] - b[0]);
  const ink = [];
  let winding = 0;
  let from = 0;
  for (const [x, direction] of crossings) {
    const was = winding;
    winding += direction;
    if (was === 0 && winding !== 0) from = x;
    else if (was !== 0 && winding === 0) ink.push([from, x]);
  }
  return ink;
}

function round(value) {
  return Math.round(value * 10) / 10;
}

// A stable string for a set of axis values, rounded to 0.1; "" for none.
function variationKey(variations) {
  if (!variations) return "";
  return Object.keys(variations).sort().map((tag) => `${tag}=${round(variations[tag])}`).join(",");
}

// Whether a character is a letter that joins: dual, right or join causing.
const joins = (char) => char !== undefined && "DRC".includes(joiningType(char));
