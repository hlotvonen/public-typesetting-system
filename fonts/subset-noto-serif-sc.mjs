// Makes fonts/NotoSerifSC-wght.ttf from Noto Serif SC's full variable font
// (fonts/subset.mjs): the characters of GB 2312's symbol rows and its first
// level (the 3,755 common hanzi), three of its second level the sample text
// needs (demo/samples.js), CJK punctuation, fullwidth forms and Latin. The
// rest of the second level would add 3,005 rarer hanzi and 2.4 MB.
//
// The font is from github.com/google/fonts, ofl/notoserifsc/NotoSerifSC[wght].ttf,
// commit cc5661d43cd4f9aad5567033a8e15ca28dc35c86 (25.1 MB).
//
// Run with: node fonts/subset-noto-serif-sc.mjs path/to/NotoSerifSC[wght].ttf

import { range, rows, subset } from "./subset.mjs";

const CODE_POINTS = [
  // GB 2312: rows 1 to 9 (symbols, kana, Greek, Cyrillic, pinyin, box
  // drawing) and 16 to 55 (the first level's hanzi), as EUC-CN's lead bytes
  // 0xA1–0xA9 and 0xB0–0xD7.
  ...rows("gb2312", 0xa1, 0xa9), ...rows("gb2312", 0xb0, 0xd7),
  ..."玷匮铤".split("").map((char) => char.codePointAt(0)), // in the sample, second level
  ...range(0x3000, 0x303f), // CJK punctuation
  ...range(0xff01, 0xff5e), ...range(0xffe0, 0xffe6), // fullwidth forms
  ...range(0x20, 0x7e), ...range(0xa0, 0xff), // Latin
  ...range(0x2010, 0x2027), ...range(0x2030, 0x205e), 0x20ac, // punctuation, euro
];

const source = process.argv[2];
if (!source) {
  console.error("Usage: node fonts/subset-noto-serif-sc.mjs path/to/NotoSerifSC[wght].ttf");
  process.exit(1);
}
await subset(source, new URL("./NotoSerifSC-wght.ttf", import.meta.url), CODE_POINTS);
