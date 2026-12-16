// The demo's worker: fonts, hyphenation, modifiers, compose() and drawing,
// off the page's main thread, so the controls stay responsive while a slow
// stack composes. The page (index.html) sends it what to set; it draws the
// text on the canvas the page gave it (an OffscreenCanvas) and sends back
// the overlays as SVG, or, without a canvas, the whole page as SVG.
//
// Messages in, each { type, ... }, handled in order:
//   canvas    { canvas }: the OffscreenCanvas to draw on
//   namedFont { id, data, name }: a font of the user's own for paragraph
//             styles and runs to name (name, "file:" and its file's name),
//             as bundled ones are; answered with namedFont { id, name } or
//             { id, error }
//   fontAxes  { id, name }: a named font's variation axes (loaded first if
//             it's a bundled one not loaded yet); answered with fontAxes
//             { id, axes } ({ tag: { min, default, max } }) or { id, error }
//   modifiers { files, taken }: users' modifier files (modifier-files.js),
//             loaded as the page loaded them
//   patterns  { id, name, data }: hyphenation patterns of the user's own,
//             for paragraph styles to name in hyphenation.language ("file:"
//             and a name), data readPatterns' { patterns, exceptions,
//             leftmin, rightmin }; answered with patterns { id, name } or
//             { id, error }
//   compose   { paragraphs, styles, frame, overlays, pixelRatio }: what to
//             set, each paragraph { text, style, objects, runs, paints },
//             style its index in styles, the paragraph styles, each with its
//             font by name; paints [{ start, end, paint }] for render.js's
//             paintOf. Only the latest is composed when several are waiting.
//             A bundled font named in it ("font": "fonts/EBGaramond.ttf", a
//             style's, a run's or a modifier's) is loaded when first named,
//             and the text set again once it is: a run's in the paragraph's
//             font till then, nothing till a style's is. A style's font that
//             isn't loaded and can't be (a font file of the user's not chosen
//             again since the page opened) is EB Garamond. frame
//             { x, y, width, height, autoHeight, side, wraps }: with
//             autoHeight, height is ignored and the frame is as tall as the
//             text.
//   svg       {}: answered with svg { markup }, the page last drawn as SVG,
//             without its overlays
// Messages out: ready {} once loaded (messages sent before then may be lost),
// hyphenation { tag, state, message } as a language's patterns are fetched
// (state "fetching", "fetched" or "failed", with the error's message),
// frame { size, frameHeight, overlays, caret, times } after drawing on the
// canvas, page { markup, frameHeight, caret, times } without one, error
// { message }; caret is caret.js's map of the lines, for selecting text on
// the page; frameHeight, the frame's as drawn (the text's, with autoHeight).

import * as hb from "https://cdn.jsdelivr.net/npm/harfbuzzjs@1.6.3/dist/index.mjs";
import bidiFactory from "https://cdn.jsdelivr.net/npm/bidi-js@1.0.3/dist/bidi.mjs";
import * as linebreak from "https://cdn.jsdelivr.net/npm/@cto.af/linebreak@5.0.0/+esm";
import { compose, createFrame } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { createHyphenator } from "../src/hyphenator.js";
import { LANGUAGES, PATTERNS_URL, patternsFor } from "./hyphenation-languages.js";
import { bidiOf } from "../src/bidi.js";
import { lineBreaksOf } from "../src/linebreak.js";
import { render } from "../src/render.js";
import { drawCanvas } from "../src/render-canvas.js";
import { overlays } from "./overlays.js";
import { caretMap } from "./caret.js";
import modifiers from "../modifiers/index.js";
import characterModifiers from "../modifiers/character.js";
import { loadModifierFiles } from "../src/modifier-files.js";

const { loadFont, shape } = shaperOf(hb);
const bidi = bidiOf(bidiFactory());
const lineBreaks = lineBreaksOf(linebreak);

// The bundled fonts, for text the chosen font has no glyphs for.
const FALLBACKS = ["fonts/EBGaramond.ttf", "fonts/NotoNaskhArabic-wght.ttf", "fonts/NotoSerifKR-wght.ttf", "fonts/NotoSerifThai-wdth-wght.ttf", "fonts/NotoSerifJP-wght.ttf",
  "fonts/NotoSerifSC-wght.ttf", "fonts/NotoSerifLao-wdth-wght.ttf", "fonts/NotoSerifKhmer-wdth-wght.ttf", "fonts/NotoSerifMyanmar-Regular.ttf",
  "fonts/NotoSerifDevanagari-wdth-wght.ttf", "fonts/NotoSerifBengali-wdth-wght.ttf", "fonts/NotoSerifGurmukhi-wght.ttf"];
// CSS pixels a point.
const PX = 96 / 72;
// A frame with auto height is set in one this tall (points), and nothing
// in it is overset.
const AUTO_HEIGHT = 1e6;

const registry = Object.fromEntries([...modifiers, ...characterModifiers].map((modifier) => [modifier.id, modifier]));
// Shaping and break candidates kept between composes (compose's options.cache).
const cache = {};
let canvas = null;
let fallbackFonts = [];
// Fonts by name, bundled ones by their file ("fonts/EBGaramond.ttf"), the
// user's by "file:" and theirs, for paragraph styles and runs naming
// theirs; bundled ones being fetched, and those that couldn't be.
const fontsByName = {};
const fetching = new Set();
const failed = new Set();
const BUNDLED = /^fonts\/[\w.-]+\.(?:ttf|otf)$/u;
const DEFAULT_FONT = "fonts/EBGaramond.ttf";
// Hyphenators by their patterns: a tag in LANGUAGES, or "file:" and a
// name for the user's own; the languages' being fetched, and those that
// couldn't be.
const hyphenators = {};
const fetchingPatterns = new Set();
const failedPatterns = new Set();
let hyphenate = null;
let last = null; // the last page drawn, for svg
let requested = null; // the last compose request, to compose again when something arrives

// Messages are handled one after another, each after the one before has
// finished (a font loads, modifier files import), so a compose never runs
// ahead of the font or modifiers sent before it. Compose requests in a row
// share one queued compose, of the latest of them; one after another
// message gets its own compose, queued after that message's, and a compose
// with a newer one queued after it is skipped.
let queue = Promise.resolve();
const next = (task) => {
  queue = queue.then(task).catch((error) => postMessage({ type: "error", message: error.message ?? String(error) }));
};
let open = null; // the queued compose requests may still join: { data, skip }
let waiting = null; // the last compose queued that hasn't run
function scheduleCompose(data) {
  if (open) {
    open.data = data;
    return;
  }
  if (waiting) waiting.skip = true;
  const mine = { data, skip: false };
  open = mine;
  waiting = mine;
  // A turn of the event loop first, so requests sent meanwhile replace this one.
  next(() => new Promise((resolve) => setTimeout(resolve, 0)).then(() => {
    if (open === mine) open = null;
    if (waiting === mine) waiting = null;
    if (!mine.skip) composeAndDraw(mine.data);
  }));
}

self.onmessage = ({ data }) => {
  if (data.type === "compose") {
    requested = data;
    scheduleCompose(data);
    return;
  }
  open = null; // a compose request after this waits for it
  next(() => handle(data));
};
postMessage({ type: "ready" });

async function handle(message) {
  if (message.type === "canvas") {
    canvas = message.canvas;
  } else if (message.type === "namedFont") {
    try {
      fontsByName[message.name] = loadFont(message.data, message.name.replace(/^file:/u, ""));
      postMessage({ type: "namedFont", id: message.id, name: message.name });
    } catch (error) {
      postMessage({ type: "namedFont", id: message.id, error: error.message ?? String(error) });
    }
  } else if (message.type === "fontAxes") {
    try {
      const named = fontsByName[message.name] ?? await loadBundled(message.name);
      if (!named) throw new Error(`${message.name || "No font"} isn't loaded`);
      postMessage({ type: "fontAxes", id: message.id, axes: named.axes ?? {} });
    } catch (error) {
      postMessage({ type: "fontAxes", id: message.id, error: error.message ?? String(error) });
    }
  } else if (message.type === "modifiers") {
    const { modifiers: loaded } = await loadModifierFiles(message.files, {
      taken: message.taken,
      builtIn: new URL("../modifiers/", import.meta.url),
      toURL: (source) => URL.createObjectURL(new Blob([source], { type: "text/javascript" })),
    });
    for (const { modifier } of loaded) registry[modifier.id] = modifier;
  } else if (message.type === "patterns") {
    try {
      const { patterns, exceptions, leftmin, rightmin } = message.data;
      // Without hyphenmins, 2 and 2: the paragraph's own settings narrow them.
      hyphenators[message.name] = createHyphenator(patterns, exceptions, { leftmin: leftmin ?? 2, rightmin: rightmin ?? 2 });
      hyphenate = hyphenateWithLoaded();
      composeAgain();
      postMessage({ type: "patterns", id: message.id, name: message.name });
    } catch (error) {
      postMessage({ type: "patterns", id: message.id, error: error.message ?? String(error) });
    }
  } else if (message.type === "svg") {
    // The text alone: no overlays, nor room for them.
    postMessage({ type: "svg", markup: last ? render(last.result, last.story, last.frame, "", { paintOf: last.paintOf, metaMargin: false }) : "" });
  }
}

function composeAndDraw({ paragraphs, styles, frame: frameOptions, overlays: shown, pixelRatio }) {
  loadNamedFonts({ paragraphs, styles });
  // A style's bundled font still loading: nothing's drawn till it's loaded.
  const loading = (name) => BUNDLED.test(name ?? "") && !fontsByName[name] && !failed.has(name);
  if (styles.some((style) => loading(style.font))) return;
  const paragraphStyles = styles.map((style) => ({
    ...style, font: fontsByName[style.font] ?? fontsByName[DEFAULT_FONT] ?? fallbackFonts[0], fallbackFonts, fonts: fontsByName,
  }));
  if (paragraphStyles.some((style) => !style.font)) return; // EB Garamond, wanted, still loading
  const story = { paragraphs: paragraphs.map(({ text, style, objects, runs }) => ({ text, style: paragraphStyles[style] ?? paragraphStyles[0], objects, runs })) };
  const paintOf = paintsOf(paragraphs);
  const { x, y, width, height, autoHeight, ...wrap } = frameOptions;
  // Auto height: set in a frame too tall for any text to be overset, then
  // drawn as tall as the text, from its top to its last line's bottom.
  const composed = createFrame(x, y, width, autoHeight ? AUTO_HEIGHT : height, wrap);
  const t0 = performance.now();
  let result;
  try {
    result = compose(story, composed, { shape, hyphenate, bidi, lineBreaks, modifiers: registry, cache });
  } catch (error) {
    postMessage({ type: "error", message: error.message });
    console.error(error);
    return;
  }
  const frame = autoHeight
    ? { ...composed, height: Math.max(result.lines.reduce((bottom, line) => Math.max(bottom, line.baseline + line.descent), y) - y, 1) }
    : composed;
  const t1 = performance.now();
  const overlayMarkup = overlays(result, story, frame, new Set(shown));
  last = { result, story, frame, paintOf };
  if (canvas) {
    const size = drawCanvas(canvas, result, frame, PX * pixelRatio, { paintOf });
    const t2 = performance.now();
    postMessage({ type: "frame", size, frameHeight: frame.height, overlays: overlayMarkup, caret: caretMap(result, story), times: { compose: t1 - t0, draw: t2 - t1 } });
  } else {
    const markup = render(result, story, frame, overlayMarkup, { paintOf });
    const t2 = performance.now();
    postMessage({ type: "page", markup, frameHeight: frame.height, caret: caretMap(result, story), times: { compose: t1 - t0, draw: t2 - t1 } });
  }
}

// A bundled font by its file, loaded now if it isn't; null for another name.
async function loadBundled(name) {
  if (!BUNDLED.test(name)) return null;
  fontsByName[name] ??= loadFont(await fetched(name, "arrayBuffer"), name.split("/").pop());
  return fontsByName[name];
}

// The bundled fonts named (in the paragraphs and their styles, and the
// default) and not loaded or being fetched, fetched; each sets the text
// again when it's loaded, or couldn't be.
function loadNamedFonts(named) {
  const found = JSON.stringify(named).match(/"font":"fonts\/[\w.-]+\.(?:ttf|otf)"/gu) ?? [];
  for (const name of new Set([DEFAULT_FONT, ...found.map((each) => each.slice(8, -1))])) {
    if (fontsByName[name] || fetching.has(name) || failed.has(name)) continue;
    fetching.add(name);
    fetched(name, "arrayBuffer")
      .then((data) => {
        fontsByName[name] = loadFont(data, name.split("/").pop());
        composeAgain();
      })
      .catch((error) => {
        console.warn(`Could not load ${name}:`, error);
        failed.add(name);
        composeAgain();
      });
  }
}

// render.js's paintOf for the paragraphs' paints: each character's, by its
// paragraph and index; null where none is given, or none at all.
function paintsOf(paragraphs) {
  if (!paragraphs.some((paragraph) => paragraph.paints?.length)) return undefined;
  const byChar = paragraphs.map(({ text, paints = [] }) => {
    const chars = new Array(text.length).fill(null);
    for (const { start, end, paint } of paints) chars.fill(paint, Math.max(start, 0), Math.min(end, text.length));
    return chars;
  });
  return (paragraph, char) => byChar[paragraph]?.[char] ?? null;
}

// US English's hyphenation patterns and the fallback fonts, fetched while
// the first font loads. Without the patterns text just isn't hyphenated;
// without the fallback fonts, text the font lacks shows as missing glyphs.
// Each composes the last request again when it arrives.
const composeAgain = () => {
  if (requested) scheduleCompose(requested);
};
const fetched = async (url, as) => {
  const response = await fetch(new URL(`../${url}`, import.meta.url));
  if (!response.ok) throw new Error(`Could not fetch ${url}`);
  return response[as]();
};

// hyphenate(text, language) with the patterns loaded: the user's by their
// name ("file:" and theirs), else the language's (patternsFor: "en-GB" has
// British English's), US English's for text in no language. Text in a
// language whose patterns are still being fetched isn't hyphenated till
// they're here; then this is made again, a new function, so compose()'s
// cache doesn't keep the breaks it found without them.
function hyphenateWithLoaded() {
  return (text, language) => {
    const name = String(language ?? "").startsWith("file:") ? language : language ? patternsFor(language) : "en-us";
    if (!name) return [];
    if (hyphenators[name]) return hyphenators[name](text);
    if (LANGUAGES[name]) fetchPatterns(name);
    return [];
  };
}

// A language's patterns (a tag in LANGUAGES), fetched once: US English's
// from hyphenation/, the others from hyph-utf8's release on jsDelivr.
function fetchPatterns(tag) {
  if (hyphenators[tag] || fetchingPatterns.has(tag) || failedPatterns.has(tag)) return;
  fetchingPatterns.add(tag);
  postMessage({ type: "hyphenation", tag, state: "fetching" });
  const { left, right, exceptions } = LANGUAGES[tag];
  const text = async (kind) => {
    const url = tag === "en-us" ? new URL(`../hyphenation/hyph-en-us.${kind}.txt`, import.meta.url) : `${PATTERNS_URL}hyph-${tag}.${kind}.txt`;
    const response = await fetch(url);
    if (!response.ok) throw new Error(`Could not fetch hyph-${tag}.${kind}.txt (${response.status})`);
    return response.text();
  };
  Promise.all([text("pat"), exceptions ? text("hyp") : ""])
    .then(([patterns, words]) => {
      hyphenators[tag] = createHyphenator(patterns, words, { leftmin: left, rightmin: right });
      hyphenate = hyphenateWithLoaded();
      postMessage({ type: "hyphenation", tag, state: "fetched" });
      composeAgain();
    })
    .catch((error) => {
      console.warn(`No ${tag} hyphenation:`, error);
      failedPatterns.add(tag);
      postMessage({ type: "hyphenation", tag, state: "failed", message: error.message ?? String(error) });
    })
    .finally(() => fetchingPatterns.delete(tag));
}
hyphenate = hyphenateWithLoaded();
fetchPatterns("en-us");
Promise.all(FALLBACKS.map(async (url) => loadFont(await fetched(url, "arrayBuffer"), url.split("/").pop())))
  .then((fonts) => {
    fallbackFonts = fonts;
    // Named by runs too.
    FALLBACKS.forEach((url, k) => { fontsByName[url] ??= fonts[k]; });
    composeAgain();
  })
  .catch((error) => console.warn("No fallback fonts:", error));
