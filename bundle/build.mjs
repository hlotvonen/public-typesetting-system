// The engine as one JavaScript module for the web: npm run build.
//
//   dist/untext.mjs       everything: harfbuzzjs (its wasm inside, as a
//                         data: URL) and bidi-js too
//   dist/untext-core.mjs  Untext's own code only: imports harfbuzzjs and
//                         bidi-js from jsDelivr, as shaper.js and bidi.js do
//
// Neither has hyphenation patterns or fonts in it. See entry.js for the
// exports. The demo page needs no build; this is for using the engine
// elsewhere.

import * as esbuild from "esbuild";
import fs from "node:fs";
import { fileURLToPath } from "node:url";

const ROOT = fileURLToPath(new URL("../", import.meta.url));
const HARFBUZZ = /^https:\/\/cdn\.jsdelivr\.net\/npm\/harfbuzzjs@/;
const BIDI = /^https:\/\/cdn\.jsdelivr\.net\/npm\/bidi-js@/;

// untext:built-in-modules → every module in modifiers/, by file name, for
// users' modifier files' "untext/<file>" imports (modifier-files.js).
const builtInModules = {
  name: "built-in-modules",
  setup(build) {
    build.onResolve({ filter: /^untext:built-in-modules$/ }, () => ({ path: "built-in-modules", namespace: "untext" }));
    build.onLoad({ filter: /.*/, namespace: "untext" }, () => {
      const files = fs.readdirSync(`${ROOT}modifiers`).filter((file) => file.endsWith(".js")).sort();
      return {
        resolveDir: ROOT,
        contents: files.map((file, i) => `import * as m${i} from "./modifiers/${file}";`).join("\n")
          + `\nexport const builtInModules = { ${files.map((file, i) => `${JSON.stringify(file)}: m${i}`).join(", ")} };`,
      };
    });
  },
};

// The jsDelivr imports → the installed packages, with harfbuzzjs's wasm in
// its loader instead of a file beside it.
const vendored = {
  name: "vendored",
  setup(build) {
    build.onResolve({ filter: HARFBUZZ }, () => ({ path: `${ROOT}node_modules/harfbuzzjs/dist/index.mjs` }));
    build.onResolve({ filter: BIDI }, () => ({ path: `${ROOT}node_modules/bidi-js/dist/bidi.mjs` }));
    build.onLoad({ filter: /harfbuzzjs[\\/]dist[\\/]harfbuzz\.js$/ }, (args) => {
      const wasmURL = 'new URL("harfbuzz.wasm",import.meta.url).href';
      const source = fs.readFileSync(args.path, "utf8");
      if (!source.includes(wasmURL)) throw new Error("harfbuzz.js no longer finds its wasm as new URL(\"harfbuzz.wasm\", import.meta.url)");
      const wasm = fs.readFileSync(new URL("harfbuzz.wasm", `file://${args.path}`)).toString("base64");
      return { contents: source.replaceAll(wasmURL, JSON.stringify(`data:application/wasm;base64,${wasm}`)), loader: "js" };
    });
  },
};

const common = {
  entryPoints: [`${ROOT}bundle/entry.js`],
  bundle: true,
  format: "esm",
  target: "es2022",
  minify: true,
  legalComments: "eof",
};

// Builds both into outdir, or only the core with coreOnly (the tests).
export async function build({ outdir = `${ROOT}dist`, coreOnly = false, logLevel = "info" } = {}) {
  const core = esbuild.build({
    ...common,
    logLevel,
    outfile: `${outdir}/untext-core.mjs`,
    external: ["https://cdn.jsdelivr.net/npm/*"],
    plugins: [builtInModules],
  });
  if (coreOnly) return core;
  return Promise.all([core, esbuild.build({
    ...common,
    logLevel,
    outfile: `${outdir}/untext.mjs`,
    // harfbuzzjs's loader imports "module" only when run in Node.
    external: ["module"],
    plugins: [builtInModules, vendored],
  })]);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) await build();
