// Makes fonts/NotoSerifJP-wght.ttf from Noto Serif JP's full variable font
// (fonts/subset.mjs): the characters of JIS X 0208 (kana, symbols, Greek,
// Cyrillic and the 2,965 kanji of its first level, the common ones), the rest
// of the kana blocks, half-width katakana, CJK punctuation, fullwidth forms
// and Latin. Its second level would add 3,390 rarer kanji and 3.1 MB.
//
// The font is from github.com/google/fonts, ofl/notoserifjp/NotoSerifJP[wght].ttf,
// commit cc5661d43cd4f9aad5567033a8e15ca28dc35c86 (13.6 MB).
//
// Run with: node fonts/subset-noto-serif-jp.mjs path/to/NotoSerifJP[wght].ttf

import { range, rows, subset } from "./subset.mjs";

const CODE_POINTS = [
  // JIS X 0208: rows 1 to 8 (symbols, kana, Greek, Cyrillic, box drawing) and
  // 16 to 47 (the first level's kanji), as EUC-JP's lead bytes 0xA1–0xA8 and
  // 0xB0–0xCF.
  ...rows("euc-jp", 0xa1, 0xa8), ...rows("euc-jp", 0xb0, 0xcf),
  ...range(0x3040, 0x309f), ...range(0x30a0, 0x30ff), ...range(0x31f0, 0x31ff), // kana
  ...range(0xff61, 0xff9f), // half-width katakana
  ...range(0x3000, 0x303f), // CJK punctuation
  ...range(0xff01, 0xff5e), ...range(0xffe0, 0xffe6), // fullwidth forms
  ...range(0x20, 0x7e), ...range(0xa0, 0xff), // Latin
  ...range(0x2010, 0x2027), ...range(0x2030, 0x205e), 0x20ac, // punctuation, euro
];

const source = process.argv[2];
if (!source) {
  console.error("Usage: node fonts/subset-noto-serif-jp.mjs path/to/NotoSerifJP[wght].ttf");
  process.exit(1);
}
await subset(source, new URL("./NotoSerifJP-wght.ttf", import.meta.url), CODE_POINTS);
