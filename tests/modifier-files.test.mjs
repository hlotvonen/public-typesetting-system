// Tests for loading users' modifier files beside the built-in ones. Modules
// are data: URLs here, as they are Blob URLs in the page.
// Run with: npm test

import { test } from "node:test";
import assert from "node:assert/strict";
import { loadModifierFiles } from "../src/modifier-files.js";
import modifierList from "../modifiers/index.js";
import characterList from "../modifiers/character.js";

const builtIn = new URL("../modifiers/", import.meta.url);
const toURL = (source) => `data:text/javascript;base64,${Buffer.from(source).toString("base64")}`;
const taken = modifierList.map((modifier) => modifier.id);
const load = (files) => loadModifierFiles(files, { taken, builtIn, toURL });

test("a user's modifier loads, importing a built-in module and a file chosen with it", async () => {
  const { modifiers, problems } = await load([
    { name: "mine.js", text: `import { applyLimits } from "public-typesetting-system/util.js";
import { half } from "./helper.js";
export default { id: "mine", name: "Mine", glue(line) { for (const e of line.expansions) applyLimits(e); }, half };` },
    { name: "helper.js", text: "export const half = (x) => x / 2;" },
  ]);
  assert.deepEqual(problems, []);
  assert.deepEqual(modifiers.map(({ modifier, file }) => [modifier.id, file]), [["mine", "mine.js"]]);
  assert.equal(modifiers[0].modifier.half(4), 2);
  const expansion = { shrink: 0, stretch: 0, limits: { shrink: 1, stretch: 2 } };
  modifiers[0].modifier.glue({ expansions: [expansion] });
  assert.deepEqual([expansion.shrink, expansion.stretch], [1, 2]);
});

test("files that can't load, aren't modifiers or take an id are left out, saying why; the rest load", async () => {
  const { modifiers, problems } = await load([
    { name: "taken.js", text: `export default { id: "justify" };` },
    { name: "broken.js", text: "export default {;" },
    { name: "number.js", text: "export default 42;" },
    { name: "elsewhere.js", text: `import x from "../engine.js"; export default { id: "elsewhere" };` },
    { name: "missing.js", text: `import x from "./nowhere.js"; export default { id: "missing" };` },
    { name: "loop.js", text: `import x from "./loop.js"; export default { id: "loop" };` },
    { name: "twice.js", text: `export default { id: "twice" };` },
    { name: "again.js", text: `export default { id: "twice" };` },
  ]);
  assert.deepEqual(modifiers.map(({ modifier }) => modifier.id), ["twice"]);
  const why = (name) => problems.find((problem) => problem.startsWith(`${name}:`)) ?? "";
  assert.match(why("taken.js"), /"justify" is taken/);
  assert.match(why("broken.js"), /SyntaxError|Unexpected/);
  assert.match(why("number.js"), /isn't a modifier/);
  assert.match(why("elsewhere.js"), /may import only/);
  assert.match(why("missing.js"), /may import only/);
  assert.match(why("loop.js"), /imports itself/);
  assert.match(why("again.js"), /"twice" is taken/);
});

test("each built-in modifier's id is its name, and its file's", async () => {
  const fs = await import("node:fs");
  const files = fs.readdirSync(builtIn).filter((file) => file.endsWith(".js") && !["index.js", "util.js", "character.js"].includes(file));
  assert.deepEqual(files.sort(), [...modifierList, ...characterList].map((modifier) => `${modifier.id}.js`).sort());
  // A character style's are ranged, and the paragraph's aren't.
  assert.ok(characterList.every((modifier) => modifier.ranged));
  assert.ok(modifierList.every((modifier) => !modifier.ranged));
});
