// Makes fonts/NotoSerifKR-wght.ttf from Noto Serif KR's full variable font
// (fonts/subset.mjs): the 2,350 syllables of KS X 1001, the modern jamo,
// Latin, punctuation, CJK punctuation and fullwidth forms.
//
// The font is from github.com/google/fonts, ofl/notoserifkr/NotoSerifKR[wght].ttf,
// commit 8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5 (23.8 MB).
//
// Run with: node fonts/subset-noto-serif-kr.mjs path/to/NotoSerifKR[wght].ttf

import { range, rows, subset } from "./subset.mjs";

const CODE_POINTS = [
  // The syllables of KS X 1001: rows 0xB0 to 0xC8 of EUC-KR.
  ...rows("euc-kr", 0xb0, 0xc8),
  // Modern conjoining jamo, for text in decomposed form.
  ...range(0x1100, 0x1112), ...range(0x1161, 0x1175), ...range(0x11a8, 0x11c2),
  ...range(0x3131, 0x318e), // compatibility jamo
  ...range(0x20, 0x7e), ...range(0xa0, 0xff), // Latin
  ...range(0x2010, 0x2027), ...range(0x2030, 0x205e), 0x20a9, 0x20ac, // punctuation, won and euro
  ...range(0x3000, 0x303f), // CJK punctuation
  ...range(0xff01, 0xff5e), ...range(0xffe0, 0xffe6), // fullwidth forms
];

const source = process.argv[2];
if (!source) {
  console.error("Usage: node fonts/subset-noto-serif-kr.mjs path/to/NotoSerifKR[wght].ttf");
  process.exit(1);
}
await subset(source, new URL("./NotoSerifKR-wght.ttf", import.meta.url), CODE_POINTS);
