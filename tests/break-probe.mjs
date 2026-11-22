// Sets paragraphs the plug-in's break probe logged (PTS-break-probe,
// indesign/README.md) again in the demo engine, with InDesign's measures:
// each character's width as PTS measured it, the hyphenation points
// InDesign's hyphenator gave and the hyphen's width there, in a column as
// wide. Prints where each composer broke the lines and where the demo does,
// to bring PTS's choices closer to the Adobe composers'.
//
//   node tests/break-probe.mjs [log] [--penalty 50] [--zone 12] [--limit 2]
//     [--composer paragraph] [--modifier align-left] [--src ../src]
//
// The log defaults to ~/Library/Logs/PTS.log. Each paragraph text is shown
// once, its last logging by each composer. The hyphen penalty, zone and limit
// are the paragraph's unless given. --src sets the engine from another copy
// of src/, to try a change without making it.

import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { pathToFileURL } from "node:url";

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const at = args.indexOf(`--${name}`);
  return at >= 0 ? args[at + 1] : fallback;
};
const logPath = args.find((arg, k) => !arg.startsWith("--") && !(k > 0 && args[k - 1].startsWith("--")))
  ?? path.join(os.homedir(), "Library/Logs/PTS.log");
const src = path.resolve(option("src", new URL("../src", import.meta.url).pathname));
const { compose, createFrame } = await import(pathToFileURL(path.join(src, "engine.js")));
const modifierList = (await import(new URL("../modifiers/index.js", import.meta.url))).default;
const registry = Object.fromEntries(modifierList.map((m) => [m.id, m]));

const font = { ascender: 0.8, descender: -0.2, upem: 1000 };

// Each paragraph's latest data by composer: by start and text. Each line's
// width is in the data since Nov 22, 2026; before, only in the lines logged
// above it ("  3: 240.03 of 253.13, ...").
const found = [];
let columns = [];
for (const line of fs.readFileSync(logPath, "utf8").split("\n")) {
  const width = line.match(/^ {2}\d+: [-\d.]+ of ([\d.]+), /);
  if (width) columns.push(Number(width[1]));
  else if (line.startsWith("Break probe, ")) columns = [];
  const at = line.indexOf("Break probe data: {");
  if (at < 0) continue;
  const data = JSON.parse(line.slice(at + "Break probe data: ".length));
  data.columns ??= columns;
  found.push(data);
  columns = [];
}
const latest = new Map();
for (const data of found) {
  const by = data.by.startsWith("PTS") ? "PTS" : "Adobe";
  const key = `${data.column}|${data.size}|${data.zone}|${data.limit}|${data.penalty}|${data.text}`;
  if (!latest.has(key)) latest.set(key, {});
  latest.get(key)[by] = data;
}

function setAgain(data) {
  const { text, hyphens, column } = data;
  // A ligature's width is all on its first letter, the others 0 (ft: 7.02,
  // 0): shared between them, so a letter shaped again before a hyphen
  // (below) isn't counted twice.
  const widths = [...data.widths];
  for (let k = 1; k < text.length; k++) {
    if (widths[k] !== 0 || !/\p{L}/u.test(text[k]) || !/\p{L}/u.test(text[k - 1])) continue;
    let first = k - 1;
    while (first > 0 && widths[first] === 0) first--;
    let last = k;
    while (last + 1 < text.length && widths[last + 1] === 0 && /\p{L}/u.test(text[last + 1])) last++;
    const share = widths[first] / (last - first + 1);
    for (let i = first; i <= last; i++) widths[i] = share;
    k = last;
  }
  const body = text.replace(/\r$/, "");
  const hyphenWidth = hyphens[0]?.[1] ?? 0;
  // Text shaped apart from the paragraph (a letter before a hyphen, say):
  // each character as wide as it first was in it.
  const widthOf = new Map([["-", hyphenWidth]]);
  [...text].forEach((char, k) => { if (!widthOf.has(char)) widthOf.set(char, widths[k] ?? 0); });
  const shape = ({ text: segment, context }) => [...segment].map((char, k) => ({
    kind: "glyph", gid: 0, char: k, font, size: 10, ascent: 8, descent: 2, x: 0, isSpace: char === " ",
    width: context?.text === body ? widths[context.start + k] ?? 0 : widthOf.get(char) ?? 0,
  }));
  // The paragraph's font size; the first logs didn't give it, but their
  // text was 12 pt.
  const size = Number(option("size", data.size ?? 12));
  const style = {
    font, fontSize: size, leading: size * 1.2, composer: option("composer", "paragraph"),
    hyphenation: {
      enabled: hyphens.length > 0, minWord: 1, minBefore: 1, minAfter: 1, capitalized: true, lastWord: true,
      limit: Number(option("limit", data.limit ?? 0)), zone: Number(option("zone", data.zone ?? 0)),
      penalty: Number(option("penalty", data.penalty ?? 50)),
    },
    modifiers: [{ id: option("modifier", "align-left"), enabled: true, params: {} }],
  };
  const paragraph = { text: body, style };
  // The widths are logged to a thousandth of a point, so a line that just
  // fit in InDesign may add up to a little over the column: it's widened by
  // the most that rounding adds to a line of a hundred characters.
  const rounding = 0.05;
  const { lines } = compose({ paragraphs: [paragraph] }, createFrame(0, 0, column + rounding, 100000),
    { shape, hyphenate: () => hyphens.map(([k]) => k), modifiers: registry });
  // One item a character: a line's end is where it ends in the text; the
  // last line's takes the paragraph's end with it.
  return lines.map((line, n) => (n === lines.length - 1 ? text.length : line.end));
}

// A paragraph's lines, each ending in "-" where it breaks inside a word.
const show = (text, ends) => {
  let from = 0;
  return ends.map((end) => {
    const line = text.slice(from, end).replace(/\r$/, "");
    const hyphen = /\p{L}/u.test(text[end - 1] ?? "") && /\p{L}/u.test(text[end] ?? "");
    from = end;
    return line + (hyphen ? "-" : "");
  });
};

let same = 0;
let total = 0;
let skipped = 0;
const bySize = new Map(); // font size → [as Adobe, paragraphs]
const ptsSame = [0, 0]; // PTS in InDesign as Adobe, not
for (const [, by] of latest) {
  const data = by.Adobe ?? by.PTS;
  // A paragraph that goes on in a frame of another width: the demo sets it
  // in one column, so it's left out.
  if (new Set(data.columns.map((w) => w.toFixed(2))).size > 1) {
    skipped++;
    continue;
  }
  const demo = setAgain(data);
  const adobe = by.Adobe?.lines;
  const pts = by.PTS?.lines;
  const match = adobe && demo.join() === adobe.join();
  total += adobe ? 1 : 0;
  same += match ? 1 : 0;
  if (adobe) {
    const size = data.size ?? 12;
    bySize.set(size, (bySize.get(size) ?? [0, 0]).map((n, k) => n + (k === 0 ? Number(match) : 1)));
  }
  if (pts && adobe) ptsSame[pts.join() === adobe.join() ? 0 : 1]++;
  console.log(`\nParagraph at ${data.start}, column ${data.column}${data.size ? `, ${data.size} pt` : ""}: demo ${adobe ? (match ? "matches Adobe" : "differs from Adobe") : "(no Adobe lines)"}`
    + (pts ? `, PTS in InDesign ${pts.join() === demo.join() ? "matches the demo" : "differs from the demo"}` : ""));
  const rows = [["Adobe", adobe], ["PTS", pts], ["demo", demo]].filter(([, ends]) => ends);
  const texts = rows.map(([name, ends]) => [name, show(data.text, ends)]);
  const height = Math.max(...texts.map(([, lines]) => lines.length));
  for (let n = 0; n < height; n++) {
    console.log(texts.map(([name, lines]) => `${name.padEnd(5)} ${(lines[n] ?? "").padEnd(42)}`).join(" | "));
  }
}
console.log(`\nBy size: ${[...bySize].sort((a, b) => a[0] - b[0]).map(([size, [s, t]]) => `${size} pt ${s} of ${t}`).join(", ")}.`);
if (ptsSame[0] + ptsSame[1]) console.log(`PTS in InDesign set ${ptsSame[0]} of ${ptsSame[0] + ptsSame[1]} as Adobe did.`);
console.log(`${same} of ${total} paragraphs set as Adobe sets them`
  + (skipped ? `; ${skipped} left out, in frames of different widths.` : "."));
