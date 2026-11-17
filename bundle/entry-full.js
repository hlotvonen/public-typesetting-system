// What untext.mjs exports: entry.js's, and the shaper and bidi made with the
// harfbuzzjs and bidi-js bundled with it, ready to pass to compose().

import * as hb from "harfbuzzjs";
import bidiFactory from "bidi-js";
import { shaperOf } from "../shaper.js";
import { bidiOf } from "../bidi.js";

export * from "./entry.js";
export const { loadFont, shape } = shaperOf(hb);
export const bidi = bidiOf(bidiFactory());
