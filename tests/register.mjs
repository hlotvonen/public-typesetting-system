// Lets the tests load shaper.js, which imports harfbuzzjs from the CDN, by
// pointing that import at the local dev dependency.
import { register } from "node:module";

register("./cdn-hooks.mjs", import.meta.url);
