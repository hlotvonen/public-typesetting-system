// TeX hyphenation patterns → hyphenate(text) → break points.
//
// Liang's algorithm, as TeX uses it. Like the shaper, this is a service
// around the engine: the InDesign plugin gets its hyphenation points from
// InDesign's dictionaries instead.
//
// patterns: the .pat.txt format, whitespace-separated patterns like "1ba".
// exceptions: the .hyp.txt format, whitespace-separated words like
// "as-so-ciate". leftmin and rightmin are the patterns' own minimums; the
// paragraph's hyphenation settings narrow them further.

export function createHyphenator(patterns, exceptions = "", { leftmin = 2, rightmin = 3 } = {}) {
  const table = new Map();
  let longest = 0;
  for (const pattern of patterns.split(/\s+/).filter(Boolean)) {
    const letters = pattern.replace(/\d/g, "");
    const values = [0];
    for (const char of pattern) {
      if (/\d/.test(char)) values[values.length - 1] = Number(char);
      else values.push(0);
    }
    table.set(letters, values);
    longest = Math.max(longest, letters.length);
  }

  const exceptionPoints = new Map();
  for (const word of exceptions.split(/\s+/).filter(Boolean)) {
    const points = [];
    let letters = 0;
    for (const char of word) {
      if (char === "-") points.push(letters);
      else letters++;
    }
    exceptionPoints.set(word.replace(/-/g, ""), points);
  }

  // Offsets inside a lowercase word where it may break.
  function wordPoints(word) {
    if (exceptionPoints.has(word)) return exceptionPoints.get(word);
    const dotted = `.${word}.`;
    const values = new Array(dotted.length + 1).fill(0);
    for (let i = 0; i < dotted.length; i++) {
      for (let j = i + 1; j <= Math.min(dotted.length, i + longest); j++) {
        const found = table.get(dotted.slice(i, j));
        if (!found) continue;
        found.forEach((value, k) => {
          if (value > values[i + k]) values[i + k] = value;
        });
      }
    }
    // values[k] is between dotted[k - 1] and dotted[k]; the word starts at 1.
    const points = [];
    for (let offset = leftmin; offset <= word.length - rightmin; offset++) {
      if (values[offset + 1] % 2 === 1) points.push(offset);
    }
    return points;
  }

  // Indices into text where a hyphen break is allowed: a break at k comes
  // between text[k - 1] and text[k]. A word is letters, the marks on them
  // (Devanagari's vowel signs) and zero width (non-)joiners, which Indic
  // patterns name.
  return function hyphenate(text) {
    const points = [];
    for (const match of text.matchAll(/[\p{L}\p{M}\u200C\u200D]+/gu)) {
      const word = match[0];
      if (word.length < leftmin + rightmin) continue;
      for (const offset of wordPoints(lowercase(word))) points.push(match.index + offset);
    }
    return points;
  };
}

// word in lowercase, as long as it is, so offsets in it are offsets in
// word: a letter whose lowercase is longer (Turkish İ) is kept as it is.
function lowercase(word) {
  const lower = word.toLowerCase();
  if (lower.length === word.length) return lower;
  return [...word].map((char) => {
    const each = char.toLowerCase();
    return each.length === char.length ? each : char;
  }).join("");
}

// A file of hyphenation patterns → { patterns, exceptions, leftmin,
// rightmin }, for createHyphenator. data is the file's text, or its bytes
// (an ArrayBuffer or a typed array) for a file in an encoding other than
// UTF-8. It reads:
//   .pat.txt  hyph-utf8's patterns, whitespace-separated ("1ba")
//   .hyp.txt  hyph-utf8's exceptions, words with hyphens ("as-so-ciate");
//             a file with no digits and a hyphen in a word is read as these
//   .tex      TeX's \patterns{...} and \hyphenation{...}, % comments left
//             out; hyph-utf8's hyphenmins, if it has them, as the minimums
//   .dic      LibreOffice's (the hyphen library's): its first line its
//             encoding, LEFTHYPHENMIN and RIGHTHYPHENMIN its minimums.
//             Patterns with a non-standard change ("c1k/k=k,1,1") are left
//             out; of levels (NEXTLEVEL), the last, which hyphenates
//             syllables, the one before it being for compound words
// leftmin and rightmin are null where the file gives none. Throws if the
// file has neither patterns nor exceptions.
export function readPatterns(data) {
  const text = typeof data === "string" ? data : decoded(data);
  let read;
  if (/\\patterns\s*\{|\\hyphenation\s*\{/u.test(text)) read = readTeX(text);
  else if (DIC_ENCODING.test(text.split(/\r?\n/u, 1)[0].trim())) read = readDic(text);
  else {
    const words = text.replace(/^\uFEFF/u, "").split(/\s+/u).filter(Boolean);
    const exceptions = !words.some((word) => /\d/u.test(word)) && words.some((word) => word.includes("-"));
    read = { patterns: exceptions ? "" : words.join("\n"), exceptions: exceptions ? words.join("\n") : "", leftmin: null, rightmin: null };
  }
  if (!read.patterns && !read.exceptions) throw new Error("No hyphenation patterns or exceptions in it");
  return read;
}

// The first line of a .dic file: an encoding's name.
const DIC_ENCODING = /^(?:utf-?8|iso-?8859-?\d+|koi8-?[ru]|(?:microsoft-)?cp-?\d+|windows-?\d+|tis-?620)$/iu;

// A file's bytes as text: in the encoding a .dic file's first line names,
// else UTF-8.
function decoded(bytes) {
  const view = bytes instanceof Uint8Array ? bytes : ArrayBuffer.isView(bytes) ? new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength) : new Uint8Array(bytes);
  const end = view.indexOf(10);
  const first = new TextDecoder("latin1").decode(view.subarray(0, end < 0 ? view.length : end)).trim();
  let label = "utf-8";
  if (DIC_ENCODING.test(first)) label = first.toLowerCase().replace(/^microsoft-/u, "").replace(/^iso(\d)/u, "iso-$1");
  try {
    return new TextDecoder(label).decode(view);
  } catch {
    return new TextDecoder("utf-8").decode(view);
  }
}

function readTeX(text) {
  const body = text.split(/\r?\n/u).map((line) => line.replace(/(^|[^\\])%.*$/u, "$1")).join("\n");
  const group = (command) => [...body.matchAll(new RegExp(`\\\\${command}\\s*\\{([^}]*)\\}`, "gu"))].map((match) => match[1]).join("\n");
  const words = (command) => group(command).split(/\s+/u).filter(Boolean).join("\n");
  // hyph-utf8's header: hyphenmins, for typesetting, else for generating.
  const mins = (kind) => text.match(new RegExp(`%\\s*${kind}:\\s*\\n%\\s*left:\\s*(\\d+)[^\\n]*\\n%\\s*right:\\s*(\\d+)`, "u"));
  const found = mins("typesetting") ?? mins("generation");
  return {
    patterns: words("patterns"), exceptions: words("hyphenation"),
    leftmin: found ? Number(found[1]) : null, rightmin: found ? Number(found[2]) : null,
  };
}

function readDic(text) {
  const lines = text.split(/\r?\n/u).slice(1).map((line) => line.trim());
  const levels = [[]];
  let leftmin = null;
  let rightmin = null;
  for (const line of lines) {
    const [keyword, value] = line.split(/\s+/u);
    if (!line || line.startsWith("%")) continue;
    if (keyword === "NEXTLEVEL") levels.push([]);
    else if (keyword === "LEFTHYPHENMIN") leftmin = Number(value) || null;
    else if (keyword === "RIGHTHYPHENMIN") rightmin = Number(value) || null;
    else if (/^[A-Z]+$/u.test(keyword)) continue; // COMPOUNDLEFTHYPHENMIN, NOHYPHEN...
    else if (!keyword.includes("/")) levels.at(-1).push(keyword);
  }
  return { patterns: levels.filter((level) => level.length).at(-1)?.join("\n") ?? "", exceptions: "", leftmin, rightmin };
}

// hyphenate(text, language) from hyphenators by language, each by its
// language tag in lowercase, and fallback for text with no language. A
// language's is its tag's, else the one of its tag without its last
// subtag, and so on ("en-gb" serves "en-GB", else "en" does), as BCP 47's
// lookup. Text in a language with none isn't hyphenated, as InDesign
// doesn't hyphenate text in [No Language] or one it has no dictionary for.
export function byLanguage(hyphenators, fallback = null) {
  return (text, language) => {
    if (!language) return fallback ? fallback(text) : [];
    const hyphenate = hyphenators[lookup(language, (tag) => Object.hasOwn(hyphenators, tag))];
    return hyphenate ? hyphenate(text) : [];
  };
}

// language's tag in lowercase, or the longest of it, its last subtags left
// out, that has(tag); null if none has.
export function lookup(language, has) {
  const subtags = String(language).toLowerCase().split(/[-_]/u);
  for (let n = subtags.length; n > 0; n--) {
    const tag = subtags.slice(0, n).join("-");
    if (has(tag)) return tag;
  }
  return null;
}
