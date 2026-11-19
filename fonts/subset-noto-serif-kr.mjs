// Makes fonts/NotoSerifKR-wght.ttf from Noto Serif KR's full variable font, with
// the subsetter that ships with harfbuzzjs. It keeps the weight axis and every
// OpenType feature, and drops hinting.
//
// The font is from github.com/google/fonts, ofl/notoserifkr/NotoSerifKR[wght].ttf,
// commit 8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5 (23.8 MB).
//
// Run with: node fonts/subset-noto-serif-kr.mjs path/to/NotoSerifKR[wght].ttf

import fs from "node:fs";

const SUBSET_WASM = new URL("../node_modules/harfbuzzjs/dist/harfbuzz-subset.wasm", import.meta.url);
const OUTPUT = new URL("./NotoSerifKR-wght.ttf", import.meta.url);

// hb.h and hb-subset.h.
const MEMORY_MODE_READONLY = 1;
const SUBSET_SETS_LAYOUT_FEATURE_TAG = 6;
const SUBSET_FLAGS_NO_HINTING = 1;

const range = (first, last) => Array.from({ length: last - first + 1 }, (_, k) => first + k);

// The 2,350 syllables of KS X 1001: rows 0xB0 to 0xC8 of EUC-KR.
function commonSyllables() {
  const decoder = new TextDecoder("euc-kr");
  return range(0xb0, 0xc8).flatMap((lead) => range(0xa1, 0xfe).map(
    (trail) => decoder.decode(new Uint8Array([lead, trail])).codePointAt(0),
  ));
}

const CODE_POINTS = [
  ...commonSyllables(),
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

const { instance } = await WebAssembly.instantiate(fs.readFileSync(SUBSET_WASM));
const hb = instance.exports;
hb._initialize();

const font = fs.readFileSync(source);
const fontAt = hb.malloc(font.length);
new Uint8Array(hb.memory.buffer).set(font, fontAt);
const blob = hb.hb_blob_create(fontAt, font.length, MEMORY_MODE_READONLY, 0, 0);
const face = hb.hb_face_create(blob, 0);

const input = hb.hb_subset_input_create_or_fail();
const unicodes = hb.hb_subset_input_unicode_set(input);
for (const code of CODE_POINTS) hb.hb_set_add(unicodes, code);
// All features: the empty set, inverted.
const features = hb.hb_subset_input_set(input, SUBSET_SETS_LAYOUT_FEATURE_TAG);
hb.hb_set_clear(features);
hb.hb_set_invert(features);
hb.hb_subset_input_set_flags(input, hb.hb_subset_input_get_flags(input) | SUBSET_FLAGS_NO_HINTING);

const subset = hb.hb_subset_or_fail(face, input);
if (!subset) throw new Error("Subsetting failed");
const result = hb.hb_face_reference_blob(subset);
const at = hb.hb_blob_get_data(result, 0);
const length = hb.hb_blob_get_length(result);
fs.writeFileSync(OUTPUT, new Uint8Array(hb.memory.buffer, at, length));
console.log(`${OUTPUT.pathname}: ${length} bytes`);
