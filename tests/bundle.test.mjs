// Tests for the bundle (bundle/build.mjs): built to a temporary folder, the
// core bundle sets text as the modules do, and users' modifier files load
// with it, importing the bundle's built-in modules as "untext/<file>". Its
// jsDelivr imports load the installed packages here, as the other tests'.
// Run with: npm test

import { test, after } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { build } from "../bundle/build.mjs";
import * as modules from "../engine.js";
import { loadFont, shape } from "../shaper.js";
import modifierList from "../modifiers/index.js";

const outdir = fs.mkdtempSync(path.join(os.tmpdir(), "untext-bundle-"));
after(() => fs.rmSync(outdir, { recursive: true, force: true }));
await build({ outdir, coreOnly: true, logLevel: "warning" });
const bundle = await import(pathToFileURL(path.join(outdir, "untext-core.mjs")).href);

const read = (file) => fs.readFileSync(new URL(`../${file}`, import.meta.url));
const toURL = (source) => `data:text/javascript;base64,${Buffer.from(source).toString("base64")}`;
const text = "Typography is the art and technique of arranging type to make written language legible, readable and appealing when displayed.";
const M = (id) => ({ id, enabled: true, params: {} });

test("the bundle sets a paragraph as the modules do", () => {
  const lines = (api, font) => {
    const registry = Object.fromEntries(api.modifiers.map((m) => [m.id, m]));
    const story = { paragraphs: [{ text, style: { font, fontSize: 10, leading: 12, composer: "paragraph", modifiers: [M("justify")] } }] };
    return api.compose(story, api.createFrame(0, 0, 120, 1000), { shape: api.shape, modifiers: registry })
      .lines.map((line) => [line.end, line.baseline, line.cost]);
  };
  const ours = lines(bundle, bundle.loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond"));
  assert.ok(ours.length > 1);
  assert.ok(ours.flat().every(Number.isFinite));
  assert.deepEqual(ours, lines({ ...modules, shape, modifiers: modifierList }, loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond")));
});

test("modifier files load with the bundle, importing its built-in modules", async () => {
  const { modifiers, problems } = await bundle.loadModifierFiles([
    { name: "mine.js", text: `import { applyLimits } from "untext/util.js";
import softJustify, { IF_IT_FITS } from "untext/soft-justify.js";
import { half } from "./helper.js";
export default { id: "mine", applyLimits, softJustify, IF_IT_FITS, half };` },
    { name: "helper.js", text: "export const half = (x) => x / 2;" },
    { name: "nowhere.js", text: `import x from "untext/nowhere.js"; export default { id: "nowhere" };` },
    { name: "taken.js", text: `export default { id: "justify" };` },
  ], { toURL });
  assert.deepEqual(problems, [
    "nowhere.js: there's no built-in module untext/nowhere.js",
    `taken.js: its id "justify" is taken`,
  ]);
  const [{ modifier }] = modifiers;
  assert.equal(modifier.half(4), 2);
  // The bundle's own modules, not copies.
  assert.equal(modifier.applyLimits, bundle.builtInModules["util.js"].applyLimits);
  assert.equal(modifier.softJustify, bundle.modifiers.find((m) => m.id === "soft-justify"));
  assert.equal(modifier.IF_IT_FITS, bundle.builtInModules["soft-justify.js"].IF_IT_FITS);
});
