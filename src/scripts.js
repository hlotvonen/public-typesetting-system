// Scripts: which writing system each character is in, and what the engine
// needs to know about each. Pure, and with no data files: JS's Unicode
// property escapes know every character's script.
//
// Scripts are ISO 15924 tags ("Arab", "Latn"), as HarfBuzz's setScript takes
// them. "Zyyy" is text in no script of its own (spaces, punctuation, digits)
// with no script around it to take; "Zzzz" a script not in SCRIPTS, left for
// HarfBuzz to guess.

// The scripts told apart, by their Unicode property names.
const SCRIPTS = [
  ["Latn", "Latin"], ["Arab", "Arabic"], ["Hebr", "Hebrew"], ["Grek", "Greek"], ["Cyrl", "Cyrillic"],
  ["Syrc", "Syriac"], ["Thaa", "Thaana"], ["Nkoo", "Nko"], ["Adlm", "Adlam"], ["Mand", "Mandaic"],
  ["Samr", "Samaritan"], ["Rohg", "Hanifi_Rohingya"], ["Yezi", "Yezidi"], ["Mong", "Mongolian"],
  ["Armn", "Armenian"], ["Geor", "Georgian"], ["Ethi", "Ethiopic"],
  ["Deva", "Devanagari"], ["Beng", "Bengali"], ["Guru", "Gurmukhi"], ["Gujr", "Gujarati"], ["Orya", "Oriya"],
  ["Taml", "Tamil"], ["Telu", "Telugu"], ["Knda", "Kannada"], ["Mlym", "Malayalam"], ["Sinh", "Sinhala"],
  ["Thai", "Thai"], ["Laoo", "Lao"], ["Tibt", "Tibetan"], ["Mymr", "Myanmar"], ["Khmr", "Khmer"],
  ["Hang", "Hangul"], ["Hira", "Hiragana"], ["Kana", "Katakana"], ["Hani", "Han"],
].map(([tag, name]) => [tag, new RegExp(`^\\p{Script=${name}}$`, "u")]);

// Written right to left.
const RTL = new Set(["Arab", "Hebr", "Syrc", "Thaa", "Nkoo", "Adlm", "Mand", "Samr", "Rohg", "Yezi"]);

// Letters join each other, so nothing may come between them: no letter
// spacing, no hyphen.
const JOINING = new Set(["Arab", "Syrc", "Nkoo", "Adlm", "Mand", "Mong", "Rohg"]);

const NEUTRAL = /^[\p{Script=Common}\p{Script=Inherited}]$/u;
const MARK = /^\p{Script=Inherited}$/u;
const LETTER = /^\p{L}$/u;
const BRACKETS = new Map([["(", ")"], ["[", "]"], ["{", "}"], ["«", "»"], ["‹", "›"], ["“", "”"], ["‘", "’"]]);
const CLOSERS = new Set(BRACKETS.values());

// A character's own script: "Latn", …; null for Common and Inherited
// characters, "Zzzz" for a script SCRIPTS doesn't name.
export function scriptOf(char) {
  if (char >= "A" && char <= "z" && LETTER.test(char)) return "Latn";
  if (NEUTRAL.test(char)) return null;
  for (const [tag, pattern] of SCRIPTS) if (pattern.test(char)) return tag;
  return "Zzzz";
}

export function isRtlScript(script) {
  return RTL.has(script);
}

export function isJoiningScript(script) {
  return JOINING.has(script);
}

// Written without spaces between words, which a line justifies by widening
// the gaps between them (the "word" expansion).
const UNSPACED = new Set(["Thai", "Laoo", "Mymr", "Khmr"]);

export function isUnspacedScript(script) {
  return UNSPACED.has(script);
}

// Letters hang from a headline (Devanagari's shirorekha, Bengali's and
// Gurmukhi's matra) that joins them into words, so nothing may come between
// them but more headline: no letter spacing.
const HEADLINE = new Set(["Deva", "Beng", "Guru"]);

export function hasHeadline(script) {
  return HEADLINE.has(script);
}

// Viramas that join the consonant before them to the one after into a
// conjunct, unseen (स्व): those of Devanagari, Bengali, Gurmukhi, Gujarati,
// Oriya, Telugu, Kannada and Malayalam, and Myanmar's and Khmer's stackers.
// Tamil's and Sinhala's show, so they part letters.
const VIRAMA = /[्্੍્୍్್്္្]‍?$/u;
const LETTER_AT = /^\p{L}/u;

// Whether the letter starting at text[at] is part of the syllable before it,
// which it's joined to by a virama (स्|व): one cluster, never split, as
// Unicode's grapheme clusters keep it (UAX #29, GB9c). HarfBuzz gives each
// its own.
export function continuesSyllable(text, at) {
  return at > 0 && LETTER_AT.test(text.slice(at, at + 2)) && VIRAMA.test(text.slice(Math.max(at - 2, 0), at));
}

// Chinese and Japanese letters: kanji (hanzi), kana, and the marks that go
// with them (々, ー), but not their punctuation, nor Hangul (Korean is set
// with spaces between its words).
const CJK_LETTER = /^(?=[\p{L}\p{Nl}])[\p{scx=Hani}\p{scx=Hira}\p{scx=Kana}]/u;
// Letters and digits set as Latin is, not full width: Ａ is Japanese.
const WESTERN = /^(?![＀-￯])(?=[\p{L}\p{Nd}])[^\p{scx=Hani}\p{scx=Hira}\p{scx=Kana}\p{scx=Hang}]/u;

// What kind of character the one starting at text[at] is, for the spacing
// around it: "cjk" (CJK_LETTER), "western" (WESTERN) or null.
export function cjkClassAt(text, at) {
  const rest = text.slice(at, at + 2);
  return CJK_LETTER.test(rest) ? "cjk" : WESTERN.test(rest) ? "western" : null;
}

// The text's runs of one script, in order, covering it: [{ start, end,
// script }], indices in UTF-16 units. As UAX #24 suggests, a character in no
// script takes the script of the text before it (a combining mark always
// does), or at the text's start the first script after it; a closing bracket
// takes its opening bracket's, so a bracketed aside in another script
// doesn't take its closer with it.
export function scriptRuns(text) {
  const chars = [...text];
  const own = chars.map(scriptOf);
  const resolved = new Array(chars.length).fill(null);
  const open = []; // { closer, script } for each bracket not yet closed
  let current = null;
  chars.forEach((char, k) => {
    if (own[k] !== null) {
      current = own[k];
    } else if (!MARK.test(char)) {
      if (BRACKETS.has(char)) {
        open.push({ closer: BRACKETS.get(char), index: k });
      } else if (CLOSERS.has(char)) {
        const at = open.findLastIndex((bracket) => bracket.closer === char);
        if (at >= 0) {
          const opener = resolved[open[at].index];
          open.length = at;
          if (opener !== null) {
            resolved[k] = opener;
            current = opener;
            return;
          }
        }
      }
    }
    resolved[k] = current;
  });
  // Text before the first script takes the first script after it.
  const first = resolved.find((script) => script !== null) ?? "Zyyy";
  for (let k = 0; k < resolved.length && resolved[k] === null; k++) resolved[k] = first;

  const runs = [];
  let index = 0;
  chars.forEach((char, k) => {
    const last = runs[runs.length - 1];
    if (last && last.script === resolved[k]) last.end += char.length;
    else runs.push({ start: index, end: index + char.length, script: resolved[k] });
    index += char.length;
  });
  return runs;
}

// The direction of text with no direction given: that of its first letter,
// as UAX #9's rules P2 and P3 take its first strong character; "ltr" if it
// has none. Bidi (plan-scripts.md, milestone B) will replace this.
export function directionOf(text) {
  for (const char of text) {
    if (!LETTER.test(char)) continue;
    return isRtlScript(scriptOf(char)) ? "rtl" : "ltr";
  }
  return "ltr";
}
