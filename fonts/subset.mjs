// Subsets a font with the subsetter that ships with harfbuzzjs, for the
// fonts/subset-*.mjs scripts: keeps the given code points, every variation
// axis and every OpenType feature, and drops hinting.

import fs from "node:fs";

const SUBSET_WASM = new URL("../node_modules/harfbuzzjs/dist/harfbuzz-subset.wasm", import.meta.url);

// hb.h and hb-subset.h.
const MEMORY_MODE_READONLY = 1;
const SUBSET_SETS_LAYOUT_FEATURE_TAG = 6;
const SUBSET_FLAGS_NO_HINTING = 1;

export const range = (first, last) => Array.from({ length: last - first + 1 }, (_, k) => first + k);

// The characters of a double-byte encoding's rows: each lead byte with each
// trail byte from 0xA1 to 0xFE, decoded (euc-kr, euc-jp), those it has.
export function rows(encoding, firstLead, lastLead) {
  const decoder = new TextDecoder(encoding);
  return range(firstLead, lastLead).flatMap((lead) => range(0xa1, 0xfe).map(
    (trail) => decoder.decode(new Uint8Array([lead, trail])),
  )).filter((char) => char.length === 1 && char !== "�").map((char) => char.codePointAt(0));
}

// Writes the subset of the font at source to output (a URL) and logs its size.
export async function subset(source, output, codePoints) {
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
  for (const code of codePoints) hb.hb_set_add(unicodes, code);
  // All features: the empty set, inverted.
  const features = hb.hb_subset_input_set(input, SUBSET_SETS_LAYOUT_FEATURE_TAG);
  hb.hb_set_clear(features);
  hb.hb_set_invert(features);
  hb.hb_subset_input_set_flags(input, hb.hb_subset_input_get_flags(input) | SUBSET_FLAGS_NO_HINTING);

  const result = hb.hb_subset_or_fail(face, input);
  if (!result) throw new Error("Subsetting failed");
  const data = hb.hb_face_reference_blob(result);
  const at = hb.hb_blob_get_data(data, 0);
  const length = hb.hb_blob_get_length(data);
  fs.writeFileSync(output, new Uint8Array(hb.memory.buffer, at, length));
  console.log(`${output.pathname}: ${length} bytes`);
}
