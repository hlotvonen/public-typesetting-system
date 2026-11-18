// Users' own modifier files, loaded beside the built-in modifiers: each a
// module whose default export is a modifier, as the built-in ones are. A
// file may import the others chosen with it ("./helper.js") and the built-in
// modules as "public-typesetting-system/<file>" ("public-typesetting-system/util.js"), and nothing else. A file
// with no default export is for the others to import. One that can't load,
// isn't a modifier or has an id already taken is left out, saying why; the
// rest load. PTS for InDesign loads a folder of them the same way.

const BUILT_IN = "public-typesetting-system/";

// An import's or export's module specifier: from "x", import "x", import("x").
const SPECIFIER = /(\bfrom\s*|\bimport\s*\(?\s*)(["'])([^"']+)\2/g;

// files: [{ name, text }]. taken: ids already in use. builtIn: the URL of the
// built-in modifiers' folder, or a function from a file name there
// ("util.js") to its module's URL. toURL(source): a URL to import a module with
// that source from (a Blob's in the page).
// Returns { modifiers: [{ modifier, file }], problems: [string] }, in the
// files' order.
export async function loadModifierFiles(files, { taken, builtIn, toURL }) {
  const byName = new Map(files.map((file) => [file.name, file]));
  const urls = new Map(); // name → its module's URL, once made
  const making = new Set();

  // The file's module URL, its imports pointed at the modules they name.
  const urlOf = (name) => {
    if (urls.has(name)) return urls.get(name);
    if (making.has(name)) throw new Error(`${name} imports itself, through the files it imports`);
    making.add(name);
    const source = byName.get(name).text.replace(SPECIFIER, (match, before, quote, specifier) => {
      let url;
      if (specifier.startsWith(BUILT_IN)) {
        const file = specifier.slice(BUILT_IN.length);
        url = typeof builtIn === "function" ? builtIn(file) : new URL(file, builtIn).href;
      } else if (specifier.startsWith("./") && byName.has(specifier.slice(2))) {
        url = urlOf(specifier.slice(2));
      } else {
        throw new Error(`it imports "${specifier}": a file may import only ${BUILT_IN}<file> and the files chosen with it`);
      }
      return `${before}${quote}${url}${quote}`;
    });
    making.delete(name);
    urls.set(name, toURL(source));
    return urls.get(name);
  };

  const ids = new Set(taken);
  const modifiers = [];
  const problems = [];
  for (const file of files) {
    try {
      const { default: modifier } = await import(urlOf(file.name));
      if (modifier === undefined) continue;
      if (modifier === null || typeof modifier !== "object" || typeof modifier.id !== "string" || modifier.id === "") {
        throw new TypeError("its default export isn't a modifier with an id");
      }
      if (ids.has(modifier.id)) throw new Error(`its id "${modifier.id}" is taken`);
      ids.add(modifier.id);
      modifiers.push({ modifier, file: file.name });
    } catch (error) {
      problems.push(`${file.name}: ${error.message ?? error}`);
    }
  }
  return { modifiers, problems };
}
