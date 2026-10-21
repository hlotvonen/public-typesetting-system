// Available modifiers, in the order they appear in the UI.

import center from "./center.js";
import justify from "./justify.js";
import semiJustify from "./semi-justify.js";
import alternateRag from "./alternate-rag.js";
import spaceAxis from "./space-axis.js";
import sentenceJustify from "./sentence-justify.js";
import continueX from "./continue-x.js";
import alternateJustify from "./alternate-justify.js";
import letterAxis from "./letter-axis.js";
import mesostic from "./mesostic.js";
import texJustify from "./tex-justify.js";
import shortWords from "./short-words.js";
import runIn from "./run-in.js";
import cascade from "./cascade.js";
import patternSize from "./pattern-size.js";

// Grouped by what they do: alignment and justification; an axis down the
// text; where lines start; where lines may break; sizes.
export default [
  center, justify, semiJustify, texJustify, sentenceJustify, alternateJustify, alternateRag,
  spaceAxis, letterAxis, mesostic,
  continueX, runIn,
  shortWords,
  cascade, patternSize,
];
