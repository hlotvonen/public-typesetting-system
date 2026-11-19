// What pts.mjs exports: entry.js's, and the shaper, bidi and line breaks made
// with the harfbuzzjs, bidi-js and @cto.af/linebreak bundled with it, ready
// to pass to compose().

import * as hb from "harfbuzzjs";
import bidiFactory from "bidi-js";
import * as linebreak from "@cto.af/linebreak";
import { shaperOf } from "../src/shaper.js";
import { bidiOf } from "../src/bidi.js";
import { lineBreaksOf } from "../src/linebreak.js";

export * from "./entry.js";
export const { loadFont, shape } = shaperOf(hb);
export const bidi = bidiOf(bidiFactory());
export const lineBreaks = lineBreaksOf(linebreak);
