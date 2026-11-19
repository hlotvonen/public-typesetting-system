// Tests for npm run build (bundle/build.mjs), built to a temporary folder:
// the package's modules and both script files set text as this repo's
// modules do, users' modifier files load with them, importing the built-in
// modules as "public-typesetting-system/<file>", and the versions of harfbuzzjs and bidi-js
// the demo imports from jsDelivr are the ones installed here.
// Run with: npm test

import { test, after } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { pathToFileURL } from "node:url";
import * as hb from "harfbuzzjs";
import { build } from "../bundle/build.mjs";
import * as engine from "../src/engine.js";
import { shaperOf } from "../src/shaper.js";
import modifierList from "../modifiers/index.js";

const outdir = fs.mkdtempSync(path.join(os.tmpdir(), "pts-dist-"));
after(() => fs.rmSync(outdir, { recursive: true, force: true }));
await build({ outdir, logLevel: "warning" });
const load = (file) => import(pathToFileURL(path.join(outdir, file)).href);
const builds = {
  package: await load("bundle/entry.js"),
  "pts-core.mjs": await load("pts-core.mjs"),
  "pts.mjs": await load("pts.mjs"),
};

const read = (file) => fs.readFileSync(new URL(`../${file}`, import.meta.url));
const toURL = (source) => `data:text/javascript;base64,${Buffer.from(source).toString("base64")}`;
const text = "Typography is the art and technique of arranging type to make written language legible, readable and appealing when displayed.";

function lines(api, { loadFont, shape }) {
  const font = loadFont(read("fonts/EBGaramond.ttf"), "EB Garamond");
  const registry = Object.fromEntries(api.modifiers.map((m) => [m.id, m]));
  const style = { font, fontSize: 10, leading: 12, composer: "paragraph", modifiers: [{ id: "justify", enabled: true, params: {} }] };
  return api.compose({ paragraphs: [{ text, style }] }, api.createFrame(0, 0, 120, 1000), { shape, modifiers: registry })
    .lines.map((line) => [line.end, line.baseline, line.cost]);
}
const expected = lines({ ...engine, modifiers: modifierList }, shaperOf(hb));

for (const [name, api] of Object.entries(builds)) {
  test(`${name} sets a paragraph as the modules do`, () => {
    assert.ok(expected.length > 1 && expected.flat().every(Number.isFinite));
    assert.deepEqual(lines(api, shaperOf(hb)), expected);
    // pts.mjs's own shaper, with the harfbuzzjs inside it.
    if (api.loadFont) assert.deepEqual(lines(api, api), expected);
  });

  test(`modifier files load with ${name}, importing its built-in modules`, async () => {
    const { modifiers, problems } = await api.loadModifierFiles([
      { name: "mine.js", text: `import { applyLimits } from "public-typesetting-system/util.js";
import softJustify, { IF_IT_FITS } from "public-typesetting-system/soft-justify.js";
import { half } from "./helper.js";
export default { id: "mine", applyLimits, softJustify, IF_IT_FITS, half };` },
      { name: "helper.js", text: "export const half = (x) => x / 2;" },
      { name: "nowhere.js", text: `import x from "public-typesetting-system/nowhere.js"; export default { id: "nowhere" };` },
      { name: "taken.js", text: `export default { id: "justify" };` },
    ], { toURL });
    assert.deepEqual(problems, [
      "nowhere.js: there's no built-in module public-typesetting-system/nowhere.js",
      `taken.js: its id "justify" is taken`,
    ]);
    const [{ modifier }] = modifiers;
    assert.equal(modifier.half(4), 2);
    // The build's own modules, not copies.
    assert.equal(modifier.applyLimits, api.builtInModules["util.js"].applyLimits);
    assert.equal(modifier.softJustify, api.modifiers.find((m) => m.id === "soft-justify"));
    assert.equal(modifier.IF_IT_FITS, api.builtInModules["soft-justify.js"].IF_IT_FITS);
  });
}

test("the package's modifiers are the ones its users' modifiers import as public-typesetting-system/<file>", async () => {
  const manifest = JSON.parse(fs.readFileSync(path.join(outdir, "package.json"), "utf8"));
  assert.equal(manifest.exports["./*.js"], "./modifiers/*.js");
  const util = await load("modifiers/util.js");
  assert.equal(builds.package.builtInModules["util.js"].applyLimits, util.applyLimits);
});

test("the demo imports the harfbuzzjs, bidi-js and @cto.af/linebreak installed here, at the package's peer versions", () => {
  const manifest = JSON.parse(fs.readFileSync(path.join(outdir, "package.json"), "utf8"));
  const devDependencies = JSON.parse(read("package.json")).devDependencies;
  for (const file of ["demo/demo-worker.js"]) {
    const urls = [...read(file).toString().matchAll(/https:\/\/cdn\.jsdelivr\.net\/npm\/((?:@[^/"]+\/)?[^@/"]+)@([^/"]+)\//g)];
    assert.ok(urls.length > 0, file);
    for (const [url, name, version] of urls) {
      assert.equal(version, devDependencies[name], `${file}: ${url}`);
      assert.equal(`^${version}`, manifest.peerDependencies[name], `${file}: ${url}`);
    }
  }
});
