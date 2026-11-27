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
  // between text[k - 1] and text[k].
  return function hyphenate(text) {
    const points = [];
    for (const match of text.matchAll(/\p{L}+/gu)) {
      const word = match[0];
      if (word.length < leftmin + rightmin) continue;
      for (const offset of wordPoints(word.toLowerCase())) points.push(match.index + offset);
    }
    return points;
  };
}

// hyphenate(text, language) from hyphenators by language: each by its
// language's primary subtag ("en" serves "en-GB"), and fallback for text
// with no language. Text in a language with none isn't hyphenated, as
// InDesign doesn't hyphenate text in [No Language] or one it has no
// dictionary for.
export function byLanguage(hyphenators, fallback = null) {
  return (text, language) => {
    if (!language) return fallback ? fallback(text) : [];
    const hyphenate = hyphenators[String(language).toLowerCase().split(/[-_]/)[0]];
    return hyphenate ? hyphenate(text) : [];
  };
}
