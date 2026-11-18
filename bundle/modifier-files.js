// Users' modifier files, loaded with the bundle. There's no modifiers folder
// beside the bundle for their "public-typesetting-system/<file>" imports, so each built-in module
// they import gets a small module of its own that re-exports what the
// bundle's copy exports: the files share the bundle's built-in modules.

import { loadModifierFiles as load } from "../src/modifier-files.js";
import modifiers from "../modifiers/index.js";
// Every module in modifiers/, by file name ("util.js"): made by build.mjs.
import { builtInModules } from "pts:built-in-modules";

export { builtInModules };

// The small modules find this copy's built-in modules in a global list, by
// their index there: a page may have more than one copy of PTS (the
// package and a script, two versions), each with its own modules.
const KEY = "pts.builtInModules";
const copies = (globalThis[Symbol.for(KEY)] ??= []);
const copy = copies.push(builtInModules) - 1;

const IDENTIFIER = /^[A-Za-z_$][\w$]*$/;
const blobURL = (source) => URL.createObjectURL(new Blob([source], { type: "text/javascript" }));

// files: [{ name, text }], as for ../modifier-files.js. taken: ids already in
// use, the built-in modifiers' by default. toURL(source): a URL to import a
// module with that source from, a Blob's by default.
// Returns { modifiers: [{ modifier, file }], problems: [string] }.
export function loadModifierFiles(files, { taken = modifiers.map((modifier) => modifier.id), toURL = blobURL } = {}) {
  const urls = new Map();
  const builtIn = (file) => {
    if (!urls.has(file)) {
      const module = builtInModules[file];
      if (!module) throw new Error(`there's no built-in module public-typesetting-system/${file}`);
      const names = Object.keys(module).filter((name) => name !== "default" && IDENTIFIER.test(name));
      urls.set(file, toURL([
        `const m = globalThis[Symbol.for(${JSON.stringify(KEY)})][${copy}][${JSON.stringify(file)}];`,
        names.length ? `export const { ${names.join(", ")} } = m;` : "",
        "default" in module ? "export default m.default;" : "",
      ].join("\n")));
    }
    return urls.get(file);
  };
  return load(files, { taken, builtIn, toURL });
}
