// The demo's "Copy text and settings as JSON" → what compose() takes, as
// index.html builds it from its controls. For setting shared settings again
// outside the demo: compare.html, scripts.
//
// font: the loaded font (shaper.js loadFont); fallbackFonts: fonts for text
// it has no glyphs for. Modifiers the stack names but the registry lacks,
// such as a user's own files, are left out.

import { createFrame, ellipse, OBJECT_CHARACTER, rectangle } from "./engine.js";
import { MARGIN } from "./render.js";

export function storyOf(settings, font, registry, fallbackFonts = []) {
  const c = settings.controls;
  const triple = (prefix, scale = 100) => ({ min: c[prefix + "Min"] / scale, desired: c[prefix + "Desired"] / scale, max: c[prefix + "Max"] / scale });
  const style = {
    font,
    fontSize: c.fontSize,
    leading: c.autoLeading ? "auto" : c.leading,
    direction: c.direction || "ltr",
    fallbackFonts,
    ...(c.language?.trim() ? { language: c.language.trim() } : {}),
    wordSpacing: triple("wordSpace"),
    letterSpacing: triple("letterSpace"),
    glyphScaling: triple("glyphScale"),
    widthAxis: { enabled: Boolean(c.widthAxis), ...triple("wdth", 1) },
    kashida: { enabled: Boolean(c.kashida), max: Math.max(c.kashidaMax ?? 1, 0) },
    indents: { left: c.indentLeft || 0, right: c.indentRight || 0, firstLine: c.indentFirstLine || 0 },
    composer: c.composer,
    tolerance: c.tolerance,
    hyphenation: {
      enabled: Boolean(c.hyphenate), minWord: c.hyphenMinWord, minBefore: c.hyphenMinBefore, minAfter: c.hyphenMinAfter,
      limit: c.hyphenLimit, penalty: c.hyphenPenalty, capitalized: Boolean(c.hyphenCapitalized),
      lastWord: c.hyphenLastWord ?? true,
    },
    modifiers: settings.modifiers.filter((use) => registry[use.id]).map((use) => ({ ...use, params: { ...use.params } })),
  };
  const object = { width: Math.max(c.objectWidth || 0, 0), height: Math.max(c.objectHeight || 0, 0) };
  const objectsIn = (text) => [...text.matchAll(new RegExp(OBJECT_CHARACTER, "g"))].map((m) => ({ char: m.index, ...object }));
  const story = { paragraphs: settings.text.split(/\r?\n/).map((text) => ({ text, style, objects: objectsIn(text) })) };
  const frame = createFrame(MARGIN, MARGIN, c.frameWidth, c.frameHeight, wrapOf(c));
  return { story, frame };
}

// The font file the settings name: a bundled font's path, else fonts/<name>.
export function fontPathOf(settings) {
  return settings.controls.bundledFont || `fonts/${settings.font}`;
}

function wrapOf(c) {
  const { wrapShape: shape, wrapX: x, wrapY: y, wrapWidth: w, wrapHeight: h, wrapOffset: offset } = c;
  if (!shape || shape === "none" || ![x, y, w, h].every(Number.isFinite) || !(w > 0 && h > 0)) return {};
  const left = MARGIN + x;
  const top = MARGIN + y;
  const points = shape === "ellipse" ? ellipse(left + w / 2, top + h / 2, w / 2, h / 2) : rectangle(left, top, w, h);
  return { side: c.wrapSide, wraps: [{ points, offset: Math.max(offset || 0, 0) }] };
}
