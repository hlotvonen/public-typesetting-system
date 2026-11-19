// The engine for the web: npm run build → dist/, the npm package.
//
//   bundle/entry.js, src/engine.js, …  the modules, as in this repo, for
//                         bundlers and Node. They import nothing from
//                         outside PTS: harfbuzzjs (and bidi-js, for mixed
//                         directions, and @cto.af/linebreak, for line
//                         breaks by UAX #14) are the user's to import and
//                         pass in, and peer dependencies of the package
//   pts.mjs            the script version, everything in one file:
//                         harfbuzzjs (its wasm inside, as a data: URL),
//                         bidi-js and @cto.af/linebreak too, with loadFont,
//                         shape, bidi and lineBreaks made with them
//                         (entry-full.js)
//   pts-core.mjs       the script version, PTS's own code only, as the
//                         package's entry.js: bring harfbuzzjs, bidi-js and
//                         @cto.af/linebreak
//
// None of them has hyphenation patterns or fonts in it. README.md is the
// package's guide. Publish with: npm publish dist

import * as esbuild from "esbuild";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = fileURLToPath(new URL("../", import.meta.url));
const VIRTUAL = "pts:built-in-modules";
const installed = (name) => JSON.parse(fs.readFileSync(`${ROOT}node_modules/${name}/package.json`, "utf8")).version;

// Every module in modifiers/, by file name, for users' modifier files'
// "public-typesetting-system/<file>" imports (bundle/modifier-files.js); from: the path from
// the importing module to modifiers/.
const builtInModulesSource = (from) => {
  const files = fs.readdirSync(`${ROOT}modifiers`).filter((file) => file.endsWith(".js")).sort();
  return files.map((file, i) => `import * as m${i} from "${from}${file}";`).join("\n")
    + `\nexport const builtInModules = { ${files.map((file, i) => `${JSON.stringify(file)}: m${i}`).join(", ")} };\n`;
};

const builtInModules = {
  name: "built-in-modules",
  setup(build) {
    build.onResolve({ filter: new RegExp(`^${VIRTUAL}$`) }, () => ({ path: VIRTUAL, namespace: "pts" }));
    build.onLoad({ filter: /.*/, namespace: "pts" }, () => ({ resolveDir: ROOT, contents: builtInModulesSource("./modifiers/") }));
  },
};

// harfbuzzjs's wasm inside, given to its Emscripten module as wasmBinary,
// so that it fetches and reads no file (nor a data: URL a page's Content
// Security Policy might not allow).
const wasmInside = {
  name: "wasm-inside",
  setup(build) {
    build.onLoad({ filter: /harfbuzzjs[\\/]dist[\\/]index\.mjs$/ }, (args) => {
      const create = "init(await createHarfBuzz());";
      const source = fs.readFileSync(args.path, "utf8");
      if (!source.includes(create)) throw new Error(`harfbuzzjs's index.mjs no longer starts HarfBuzz with ${create}`);
      const wasm = fs.readFileSync(path.join(path.dirname(args.path), "harfbuzz.wasm")).toString("base64");
      const binary = `Uint8Array.from(atob(${JSON.stringify(wasm)}), (c) => c.charCodeAt(0))`;
      return { contents: source.replace(create, `init(await createHarfBuzz({ wasmBinary: ${binary} }));`), loader: "js" };
    });
  },
};

// Licences, as a comment at the top: PTS's, and in pts.mjs the
// vendored packages' too.
const licence = (name, file) => `${name}\n\n${fs.readFileSync(`${ROOT}${file}`, "utf8").trim()}`;
const comment = (...texts) => ({ js: `/*!\n${texts.join("\n\n----\n\n").replaceAll("*/", "* /")}\n*/` });
const PTS = licence("Public Typesetting System", "LICENSE");

const common = {
  absWorkingDir: ROOT,
  bundle: true,
  format: "esm",
  target: "es2022",
  legalComments: "eof",
};

// The modules entry.js imports, copied as they are, and the package.json.
async function buildPackage(outdir) {
  const { metafile } = await esbuild.build({
    ...common, entryPoints: ["bundle/entry.js"], write: false, metafile: true, logLevel: "silent", plugins: [builtInModules],
  });
  for (const [file, { imports }] of Object.entries(metafile.inputs)) {
    if (file.startsWith("pts:")) continue;
    const outside = imports.filter((imported) => imported.external);
    if (outside.length) throw new Error(`${file} imports ${outside.map((imported) => imported.path).join(", ")}: the package's modules import only each other`);
    const source = fs.readFileSync(`${ROOT}${file}`, "utf8").replaceAll(`"${VIRTUAL}"`, `"./built-in-modules.js"`);
    fs.mkdirSync(path.dirname(`${outdir}/${file}`), { recursive: true });
    fs.writeFileSync(`${outdir}/${file}`, source);
  }
  fs.writeFileSync(`${outdir}/bundle/built-in-modules.js`, `// Made by bundle/build.mjs.\n${builtInModulesSource("../modifiers/")}`);
  for (const file of ["LICENSE", "modifiers/README.md"]) fs.copyFileSync(`${ROOT}${file}`, `${outdir}/${file}`);
  fs.copyFileSync(`${ROOT}bundle/README.md`, `${outdir}/README.md`);

  const repo = JSON.parse(fs.readFileSync(`${ROOT}package.json`, "utf8"));
  fs.writeFileSync(`${outdir}/package.json`, `${JSON.stringify({
    name: repo.name,
    version: repo.version,
    description: "A paragraph composer with hookable line breaking and alignment, for the web.",
    author: repo.author,
    license: repo.license,
    type: "module",
    exports: {
      ".": "./bundle/entry.js",
      // Users' modifiers import the built-in modules as "public-typesetting-system/<file>".
      "./*.js": "./modifiers/*.js",
      "./pts.mjs": "./pts.mjs",
      "./pts-core.mjs": "./pts-core.mjs",
      "./package.json": "./package.json",
    },
    // What cdn.jsdelivr.net/npm/public-typesetting-system and unpkg.com/public-typesetting-system serve.
    jsdelivr: "pts.mjs",
    unpkg: "pts.mjs",
    // The versions tested with, and later ones.
    peerDependencies: {
      harfbuzzjs: `^${installed("harfbuzzjs")}`, "bidi-js": `^${installed("bidi-js")}`,
      "@cto.af/linebreak": `^${installed("@cto.af/linebreak")}`,
    },
    peerDependenciesMeta: { "bidi-js": { optional: true }, "@cto.af/linebreak": { optional: true } },
  }, null, 2)}\n`);
}

// targets: which of "package", "core" (pts-core.mjs) and "full"
// (pts.mjs) to build. Without an outdir, dist/ is emptied first.
export async function build({ outdir, targets = ["package", "core", "full"], logLevel = "info" } = {}) {
  if (!outdir) {
    outdir = `${ROOT}dist`;
    fs.rmSync(outdir, { recursive: true, force: true });
  }
  const builds = [];
  if (targets.includes("package")) builds.push(buildPackage(outdir));
  if (targets.includes("core")) {
    builds.push(esbuild.build({
      ...common, logLevel, minify: true,
      entryPoints: ["bundle/entry.js"],
      outfile: `${outdir}/pts-core.mjs`,
      banner: comment(PTS),
      plugins: [builtInModules],
    }));
  }
  if (targets.includes("full")) {
    builds.push(esbuild.build({
      ...common, logLevel, minify: true,
      entryPoints: ["bundle/entry-full.js"],
      outfile: `${outdir}/pts.mjs`,
      banner: comment(
        PTS, licence("harfbuzzjs", "node_modules/harfbuzzjs/LICENSE"), licence("bidi-js", "node_modules/bidi-js/LICENSE.txt"),
        licence("@cto.af/linebreak", "node_modules/@cto.af/linebreak/LICENSE"),
        // Its package has no licence file, only "MIT" in package.json.
        "@cto.af/unicode-trie-runtime\n\nMIT, by Devon Govett and contributors.",
      ),
      // harfbuzzjs's loader imports "module" only when run in Node.
      external: ["module"],
      plugins: [builtInModules, wasmInside],
    }));
  }
  await Promise.all(builds);
  return outdir;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) await build();
