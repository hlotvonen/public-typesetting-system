// The hyphenation patterns the demo can use: hyph-utf8's
// (https://github.com/hyphenation/tex-hyphen), each fetched from jsDelivr
// when text first needs it, but US English's, which are in hyphenation/.
// Each by its tag, with its name, its hyphenmins (the fewest letters
// before and after a hyphen the patterns were made for: the typesetting
// ones in its .tex file, else the generation ones) and whether it has a
// .hyp.txt of exceptions. Thai's are left out: TeX uses them to find
// breaks between words, which linebreak.js does here, not to hyphenate.

import { lookup } from "../src/hyphenator.js";

// The release fetched from, so the patterns don't change under the demo.
export const PATTERNS_URL = "https://cdn.jsdelivr.net/gh/hyphenation/tex-hyphen@CTAN-2024.12.31/hyph-utf8/tex/generic/hyph-utf8/patterns/txt/";

const L = (name, left, right, exceptions = false) => ({ name, left, right, exceptions });
export const LANGUAGES = {
  "af": L("Afrikaans", 1, 2, true),
  "sq": L("Albanian", 2, 2),
  "grc": L("Ancient Greek", 1, 1),
  "hy": L("Armenian", 1, 2),
  "as": L("Assamese", 1, 1),
  "eu": L("Basque", 2, 2),
  "be": L("Belarusian", 2, 2),
  "bn": L("Bengali", 1, 1),
  "bg": L("Bulgarian", 2, 2),
  "ca": L("Catalan", 2, 2, true),
  "cu": L("Church Slavonic", 1, 2, true),
  "la-x-classic": L("Classical Latin", 2, 2),
  "cop": L("Coptic", 1, 1),
  "hr": L("Croatian", 2, 2),
  "cs": L("Czech", 2, 3, true),
  "da": L("Danish", 2, 2),
  "nl": L("Dutch", 2, 2, true),
  "en-gb": L("English (British)", 2, 3, true),
  "en-us": L("English (US)", 2, 3, true),
  "eo": L("Esperanto", 2, 2),
  "et": L("Estonian", 2, 3),
  "mul-ethi": L("Ethiopic script", 1, 1),
  "fi": L("Finnish", 2, 2),
  "fi-x-school": L("Finnish (school)", 1, 1),
  "fr": L("French", 2, 2),
  "fur": L("Friulan", 2, 2),
  "gl": L("Galician", 2, 2),
  "ka": L("Georgian", 1, 2),
  "de-1996": L("German", 2, 2),
  "de-ch-1901": L("German (Swiss, traditional)", 2, 2),
  "de-1901": L("German (traditional)", 2, 2),
  "el-monoton": L("Greek (monotonic)", 1, 1),
  "el-polyton": L("Greek (polytonic)", 1, 1),
  "gu": L("Gujarati", 1, 1),
  "hi": L("Hindi", 1, 1),
  "hu": L("Hungarian", 2, 2),
  "is": L("Icelandic", 2, 2),
  "id": L("Indonesian", 2, 2, true),
  "ia": L("Interlingua", 2, 2, true),
  "ga": L("Irish", 2, 3, true),
  "it": L("Italian", 2, 2),
  "kn": L("Kannada", 1, 1),
  "kmr": L("Kurmanji", 2, 2),
  "la": L("Latin", 2, 2),
  "lv": L("Latvian", 2, 2),
  "la-x-liturgic": L("Liturgical Latin", 2, 2),
  "lt": L("Lithuanian", 2, 2),
  "mk": L("Macedonian", 2, 2),
  "ml": L("Malayalam", 1, 1),
  "mr": L("Marathi", 1, 1),
  "mn-cyrl": L("Mongolian (Cyrillic)", 2, 2),
  "nb": L("Norwegian Bokmål", 2, 2, true),
  "nn": L("Norwegian Nynorsk", 2, 2, true),
  "oc": L("Occitan", 2, 2),
  "or": L("Odia", 1, 1),
  "pi": L("Pali", 1, 2),
  "pms": L("Piedmontese", 2, 2),
  "zh-latn-pinyin": L("Pinyin", 1, 2),
  "pl": L("Polish", 2, 2, true),
  "pt": L("Portuguese", 2, 3, true),
  "pa": L("Punjabi", 1, 1),
  "ro": L("Romanian", 2, 2),
  "rm": L("Romansh", 2, 2),
  "ru": L("Russian", 2, 2, true),
  "sa": L("Sanskrit", 1, 3),
  "sr-cyrl": L("Serbian (Cyrillic)", 2, 2, true),
  "sh-cyrl": L("Serbo-Croatian (Cyrillic)", 2, 2, true),
  "sh-latn": L("Serbo-Croatian (Latin)", 2, 2, true),
  "sk": L("Slovak", 2, 3, true),
  "sl": L("Slovenian", 2, 2),
  "es": L("Spanish", 2, 2),
  "sv": L("Swedish", 2, 2),
  "ta": L("Tamil", 1, 1),
  "te": L("Telugu", 1, 1),
  "tr": L("Turkish", 2, 2),
  "tk": L("Turkmen", 2, 2),
  "uk": L("Ukrainian", 2, 2),
  "hsb": L("Upper Sorbian", 2, 2, true),
  "cy": L("Welsh", 2, 3),
};

// Languages whose patterns go by another tag: English's are US English's,
// German's the reformed spelling's, Serbian in Latin script Serbo-Croatian's.
const ALIASES = {
  en: "en-us", de: "de-1996", el: "el-monoton", mn: "mn-cyrl", no: "nb", sh: "sh-latn", sr: "sr-cyrl", "sr-latn": "sh-latn", bs: "sh-latn",
};

// The tag in LANGUAGES of a language's patterns (BCP 47, any case: "de-CH"
// has German's), or null if there are none.
export function patternsFor(language) {
  if (!language) return null;
  const tag = lookup(language, (each) => Object.hasOwn(LANGUAGES, each) || Object.hasOwn(ALIASES, each));
  return tag === null ? null : ALIASES[tag] ?? tag;
}
