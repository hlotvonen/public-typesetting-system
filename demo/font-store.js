// The demo's own font files, kept in this browser (IndexedDB) so the page
// has them again when it opens: each by its name ("file:" and the file's
// name), its data an ArrayBuffer. A convenience: where IndexedDB isn't
// there or refuses (a private window, storage blocked), nothing is kept
// and nothing fails.

const DB = "pts-demo-fonts";
const STORE = "fonts";

function opened() {
  return new Promise((resolve, reject) => {
    if (typeof indexedDB === "undefined") {
      reject(new Error("No IndexedDB"));
      return;
    }
    const request = indexedDB.open(DB, 1);
    request.onupgradeneeded = () => request.result.createObjectStore(STORE);
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

// Runs one request on the store; its result, or null if it can't.
async function run(mode, make) {
  try {
    const db = await opened();
    return await new Promise((resolve, reject) => {
      const transaction = db.transaction(STORE, mode);
      const request = make(transaction.objectStore(STORE));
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
    console.warn("Fonts not kept:", error);
    return null;
  }
}

// Keeps a font file's data (a copy: the caller's may be handed on).
export const keepFont = (name, data) => run("readwrite", (store) => store.put(data.slice(0), name));

// The fonts kept: [{ name, data }].
export async function keptFonts() {
  const names = (await run("readonly", (store) => store.getAllKeys())) ?? [];
  const data = (await run("readonly", (store) => store.getAll())) ?? [];
  return names.map((name, k) => ({ name: String(name), data: data[k] })).filter((font) => font.data instanceof ArrayBuffer);
}

// Forgets them all.
export const forgetFonts = () => run("readwrite", (store) => store.clear());
