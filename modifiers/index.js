// Available modifiers, in the order they appear in the UI.

import left from "./left.js";
import right from "./right.js";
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
import avoidRunts from "./avoid-runts.js";
import runIn from "./run-in.js";
import cascade from "./cascade.js";
import patternSize from "./pattern-size.js";
import softJustify from "./soft-justify.js";
import fuzzyD from "./fuzzy-d.js";
import swissRag from "./swiss-rag.js";
import supportedRag from "./supported-rag.js";
import tailShift from "./tail-shift.js";
import shortLastRight from "./short-last-right.js";
import direction from "./direction.js";
import kashida from "./kashida.js";

// Grouped by what they do: alignment and justification; what justifying may
// stretch; an axis down the text; where lines start; where lines may break;
// sizes; baseline shifts; the paragraph's direction.
export default [
  left, right, center, justify, semiJustify, softJustify, fuzzyD, swissRag, texJustify, sentenceJustify, alternateJustify, alternateRag, shortLastRight,
  kashida, direction,
  spaceAxis, letterAxis, mesostic,
  continueX, runIn,
  shortWords, avoidRunts, supportedRag,
  cascade, patternSize,
  tailShift,
];
