// The demo's own font files and hyphenation patterns, kept in this browser
// (IndexedDB) so the page has them again when it opens: each by its name
// ("file:" and the file's name). A font's data is an ArrayBuffer; patterns'
// are readPatterns' { patterns, exceptions, leftmin, rightmin }. A
// convenience: where IndexedDB isn't there or refuses (a private window,
// storage blocked), nothing is kept and nothing fails.

// A kind of file kept, in a database of its own: keep(name, data), kept()
// (those whose data is valid(data): [{ name, data }]) and forget() (them all).
function fileStore(database, store, what, valid) {
  function opened() {
    return new Promise((resolve, reject) => {
      if (typeof indexedDB === "undefined") {
        reject(new Error("No IndexedDB"));
        return;
      }
      const request = indexedDB.open(database, 1);
      request.onupgradeneeded = () => request.result.createObjectStore(store);
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
  }

  // Runs one request on the store; its result, or null if it can't.
  async function run(mode, make) {
    try {
      const db = await opened();
      return await new Promise((resolve, reject) => {
        const transaction = db.transaction(store, mode);
        const request = make(transaction.objectStore(store));
        transaction.oncomplete = () => {
          db.close();
          resolve(request.result);
        };
        transaction.onerror = () => {
          db.close();
          reject(transaction.error);
        };
      });
    } catch (error) {
      console.warn(`${what} not kept:`, error);
      return null;
    }
  }

  return {
    keep: (name, data) => run("readwrite", (each) => each.put(data, name)),
    async kept() {
      const names = (await run("readonly", (each) => each.getAllKeys())) ?? [];
      const data = (await run("readonly", (each) => each.getAll())) ?? [];
      return names.map((name, k) => ({ name: String(name), data: data[k] })).filter((file) => valid(file.data));
    },
    forget: () => run("readwrite", (each) => each.clear()),
  };
}

const fonts = fileStore("pts-demo-fonts", "fonts", "Fonts", (data) => data instanceof ArrayBuffer);
const patterns = fileStore("pts-demo-hyphenation", "patterns", "Hyphenation patterns",
  (data) => typeof data?.patterns === "string" && typeof data?.exceptions === "string");

// Keeps a font file's data (a copy: the caller's may be handed on).
export const keepFont = (name, data) => fonts.keep(name, data.slice(0));
// The fonts kept: [{ name, data }].
export const keptFonts = fonts.kept;
// Forgets them all.
export const forgetFonts = fonts.forget;

// Keeps hyphenation patterns, readPatterns' { patterns, exceptions,
// leftmin, rightmin }.
export const keepPatterns = patterns.keep;
// The patterns kept: [{ name, data }].
export const keptPatterns = patterns.kept;
// Forgets them all.
export const forgetPatterns = patterns.forget;
