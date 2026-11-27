// The demo's worker: fonts, hyphenation, modifiers, compose() and drawing,
// off the page's main thread, so the controls stay responsive while a slow
// stack composes. The page (index.html) sends it what to set; it draws the
// text on the canvas the page gave it (an OffscreenCanvas) and sends back
// the overlays as SVG, or, without a canvas, the whole page as SVG.
//
// Messages in, each { type, ... }, handled in order:
//   canvas    { canvas }: the OffscreenCanvas to draw on
//   font      { id, data, name }: the font to set the text in; answered with
//             font { id, name, axes } or { id, error }
//   modifiers { files, taken }: users' modifier files (modifier-files.js),
//             loaded as the page loaded them
//   compose   { paragraphs, style, frame, overlays, pixelRatio }: what to
//             set, each paragraph { text, objects, runs, paints }, paints
//             [{ start, end, paint }] for render.js's paintOf. Only the
//             latest is composed when several are waiting.
//   svg       {}: answered with svg { markup }, the page last drawn as SVG
// Messages out: ready {} once loaded (messages sent before then may be lost),
// frame { size, overlays, caret, times } after drawing on the canvas, page
// { markup, caret, times } without one, error { message }; caret is
// caret.js's map of the lines, for selecting text on the page.

import * as hb from "https://cdn.jsdelivr.net/npm/harfbuzzjs@1.6.3/dist/index.mjs";
import bidiFactory from "https://cdn.jsdelivr.net/npm/bidi-js@1.0.3/dist/bidi.mjs";
import * as linebreak from "https://cdn.jsdelivr.net/npm/@cto.af/linebreak@5.0.0/+esm";
import { compose, createFrame } from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import { byLanguage, createHyphenator } from "../src/hyphenator.js";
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

const PATTERNS = "hyphenation/hyph-en-us.pat.txt";
const EXCEPTIONS = "hyphenation/hyph-en-us.hyp.txt";
// The bundled fonts, for text the chosen font has no glyphs for.
const FALLBACKS = ["fonts/EBGaramond.ttf", "fonts/NotoNaskhArabic-wght.ttf", "fonts/NotoSerifKR-wght.ttf", "fonts/NotoSerifThai-wdth-wght.ttf", "fonts/NotoSerifJP-wght.ttf",
  "fonts/NotoSerifSC-wght.ttf", "fonts/NotoSerifLao-wdth-wght.ttf", "fonts/NotoSerifKhmer-wdth-wght.ttf", "fonts/NotoSerifMyanmar-Regular.ttf",
  "fonts/NotoSerifDevanagari-wdth-wght.ttf", "fonts/NotoSerifBengali-wdth-wght.ttf", "fonts/NotoSerifGurmukhi-wght.ttf"];
// CSS pixels a point.
const PX = 96 / 72;

const registry = Object.fromEntries([...modifiers, ...characterModifiers].map((modifier) => [modifier.id, modifier]));
// Shaping and break candidates kept between composes (compose's options.cache).
const cache = {};
let canvas = null;
let font = null;
let fallbackFonts = [];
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
  } else if (message.type === "font") {
    try {
      font = loadFont(message.data, message.name);
      postMessage({ type: "font", id: message.id, name: font.name, axes: font.axes });
    } catch (error) {
      postMessage({ type: "font", id: message.id, error: error.message ?? String(error) });
    }
  } else if (message.type === "modifiers") {
    const { modifiers: loaded } = await loadModifierFiles(message.files, {
      taken: message.taken,
      builtIn: new URL("../modifiers/", import.meta.url),
      toURL: (source) => URL.createObjectURL(new Blob([source], { type: "text/javascript" })),
    });
    for (const { modifier } of loaded) registry[modifier.id] = modifier;
  } else if (message.type === "svg") {
    postMessage({ type: "svg", markup: last ? render(last.result, last.story, last.frame, last.overlays, { paintOf: last.paintOf }) : "" });
  }
}

function composeAndDraw({ paragraphs, style, frame: frameOptions, overlays: shown, pixelRatio }) {
  if (!font) return;
  const paragraphStyle = { ...style, font, fallbackFonts };
  const story = { paragraphs: paragraphs.map(({ text, objects, runs }) => ({ text, style: paragraphStyle, objects, runs })) };
  const paintOf = paintsOf(paragraphs);
  const { x, y, width, height, ...wrap } = frameOptions;
  const frame = createFrame(x, y, width, height, wrap);
  const t0 = performance.now();
  let result;
  try {
    result = compose(story, frame, { shape, hyphenate, bidi, lineBreaks, modifiers: registry, cache });
  } catch (error) {
    postMessage({ type: "error", message: error.message });
    console.error(error);
    return;
  }
  const t1 = performance.now();
  const overlayMarkup = overlays(result, story, frame, new Set(shown));
  last = { result, story, frame, overlays: overlayMarkup, paintOf };
  if (canvas) {
    const size = drawCanvas(canvas, result, frame, PX * pixelRatio, { paintOf });
    const t2 = performance.now();
    postMessage({ type: "frame", size, overlays: overlayMarkup, caret: caretMap(result, story), times: { compose: t1 - t0, draw: t2 - t1 } });
  } else {
    const markup = render(result, story, frame, overlayMarkup, { paintOf });
    const t2 = performance.now();
    postMessage({ type: "page", markup, caret: caretMap(result, story), times: { compose: t1 - t0, draw: t2 - t1 } });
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

// Hyphenation patterns and fallback fonts, while the first font loads.
// Without the patterns text just isn't hyphenated; without the fallback
// fonts, text the font lacks shows as missing glyphs. Each composes the
// last request again when it arrives.
const composeAgain = () => {
  if (requested) scheduleCompose(requested);
};
const fetched = async (url, as) => {
  const response = await fetch(new URL(`../${url}`, import.meta.url));
  if (!response.ok) throw new Error(`Could not fetch ${url}`);
  return response[as]();
};
Promise.all([fetched(PATTERNS, "text"), fetched(EXCEPTIONS, "text")])
  .then(([patterns, exceptions]) => {
    // US English for text in English or in no language; text in another
    // language isn't hyphenated, there being no patterns for it here.
    const english = createHyphenator(patterns, exceptions);
    hyphenate = byLanguage({ en: english }, english);
    composeAgain();
  })
  .catch((error) => console.error(error));
Promise.all(FALLBACKS.map(async (url) => loadFont(await fetched(url, "arrayBuffer"), url.split("/").pop())))
  .then((fonts) => { fallbackFonts = fonts; composeAgain(); })
  .catch((error) => console.warn("No fallback fonts:", error));
