// Modifiers a character style applies to some of a paragraph's text: each
// is ranged, working on params.ranges alone (modifiers/README.md). In the
// order the demo lists them. Not in index.js: the plug-in has no
// character styles' modifiers, nor the decorate hook, so it doesn't list
// them.

import highlight from "./highlight.js";
import marks from "./marks.js";
import ramp from "./ramp.js";
import keepTogether from "./keep-together.js";
import exemptFromJustification from "./exempt-from-justification.js";
import fitToWidth from "./fit-to-width.js";
import sperrsatz from "./sperrsatz.js";
import gradient from "./gradient.js";
import colorByPlace from "./color-by-place.js";
import hide from "./hide.js";
import jitter from "./jitter.js";
import wordRotate from "./word-rotate.js";
import label from "./label.js";
import warichu from "./warichu.js";
import ruby from "./ruby.js";
import wave from "./wave.js";
import tornado from "./tornado.js";
import humaneTitle from "./humane-title.js";
import humaneBody from "./humane-body.js";
import flowType from "./flow-type.js";
import monospace from "./monospace.js";

export default [
  highlight, marks, label, gradient, colorByPlace, hide, jitter, wordRotate, wave, tornado, humaneTitle, humaneBody, flowType, ramp, sperrsatz, monospace, fitToWidth, keepTogether, exemptFromJustification, warichu, ruby,
];
